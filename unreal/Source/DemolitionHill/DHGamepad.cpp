// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHGamepad.h"

#include "DemolitionHill.h"

#if PLATFORM_WINDOWS

#include "Async/Async.h"
#include "Features/IModularFeatures.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "GenericPlatform/IInputInterface.h"
#include "HAL/PlatformProcess.h"
#include "IInputDevice.h"
#include "IInputDeviceModule.h"

#include "Windows/AllowWindowsPlatformTypes.h"
#include <hidsdi.h>
#include <setupapi.h>
#include "Windows/HideWindowsPlatformTypes.h"

namespace
{
	using dh::port::PadButton;
	using dh::port::PadKind;
	using dh::port::PadNow;

	constexpr double LookEvery = 2.0;    // s, for new ones
	constexpr double FirstRepeat = 0.2;  // s, as Unreal has it for an Xbox's
	constexpr double NextRepeat = 0.1;
	constexpr double JustNow = 0.5;      // s
	constexpr double RumblesFor = 20.0;  // s after it was last touched: it may lie on a table
	constexpr double RumbleAgain = 1.0;  // s; they stop by themselves
	constexpr float StickMoved = 0.25f;
	constexpr int32 ButtonCount = int32(PadButton::Count);

	const FGamepadKeyNames::Type& NameOf(int32 Button)
	{
		static const FGamepadKeyNames::Type Names[ButtonCount] = {
			FGamepadKeyNames::FaceButtonBottom, FGamepadKeyNames::FaceButtonRight, FGamepadKeyNames::FaceButtonLeft, FGamepadKeyNames::FaceButtonTop,
			FGamepadKeyNames::LeftShoulder, FGamepadKeyNames::RightShoulder, FGamepadKeyNames::LeftTriggerThreshold, FGamepadKeyNames::RightTriggerThreshold,
			FGamepadKeyNames::SpecialLeft, FGamepadKeyNames::SpecialRight, FGamepadKeyNames::LeftThumb, FGamepadKeyNames::RightThumb,
			FGamepadKeyNames::DPadUp, FGamepadKeyNames::DPadDown, FGamepadKeyNames::DPadLeft, FGamepadKeyNames::DPadRight,
			FGamepadKeyNames::LeftStickUp, FGamepadKeyNames::LeftStickDown, FGamepadKeyNames::LeftStickLeft, FGamepadKeyNames::LeftStickRight,
			FGamepadKeyNames::RightStickUp, FGamepadKeyNames::RightStickDown, FGamepadKeyNames::RightStickLeft, FGamepadKeyNames::RightStickRight,
		};
		return Names[Button];
	}

	struct FPad
	{
		FString Path;
		PadKind Kind = PadKind::None;
		bool bBluetooth = false;
		HANDLE Device = INVALID_HANDLE_VALUE;
		TArray<uint8> In, Out;
		OVERLAPPED Reading{}, Writing{};
		bool bReading = false, bWriting = false;
		bool bGone = false;

		FInputDeviceId Id = INPUTDEVICEID_NONE;
		PadNow Now;
		double RepeatAt[ButtonCount] = {};
		double UsedAt = -1e9;
		float Heavy = 0.0f, Light = 0.0f;
		uint8 SentHeavy = 0, SentLight = 0;
		double SentAt = 0.0;
		uint8 Sent = 0;

		~FPad()
		{
			if (Device != INVALID_HANDLE_VALUE)
			{
				DWORD Bytes = 0;
				CancelIo(Device);
				if (bReading)
				{
					GetOverlappedResult(Device, &Reading, &Bytes, 1);
				}
				if (bWriting)
				{
					GetOverlappedResult(Device, &Writing, &Bytes, 1);
				}
				CloseHandle(Device);
			}
			for (OVERLAPPED* Each : {&Reading, &Writing})
			{
				if (Each->hEvent)
				{
					CloseHandle(Each->hEvent);
				}
			}
		}
	};

	/** Steam, with its own support for them on, says which ones a game shouldn't read itself. */
	bool SteamHasIt(uint16 Vendor, uint16 Product)
	{
		return FPlatformMisc::GetEnvironmentVariable(TEXT("SDL_GAMECONTROLLER_IGNORE_DEVICES")).Contains(FString::Printf(TEXT("0x%04x/0x%04x"), Vendor, Product));
	}

	TSharedPtr<FPad> Open(const FString& Path)
	{
		HANDLE Asking = CreateFileW(*Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
		if (Asking == INVALID_HANDLE_VALUE)
		{
			return nullptr;
		}
		HIDD_ATTRIBUTES About{};
		About.Size = sizeof(About);
		HIDP_CAPS Can{};
		PHIDP_PREPARSED_DATA Data = nullptr;
		const bool bKnown = HidD_GetAttributes(Asking, &About) && HidD_GetPreparsedData(Asking, &Data);
		if (bKnown)
		{
			HidP_GetCaps(Data, &Can);
			HidD_FreePreparsedData(Data);
		}
		CloseHandle(Asking);
		const PadKind Kind = bKnown ? dh::port::pad_kind(About.VendorID, About.ProductID) : PadKind::None;
		if (Kind == PadKind::None || Can.UsagePage != 1 || (Can.Usage != 5 && Can.Usage != 4) || Can.InputReportByteLength < 10 || SteamHasIt(About.VendorID, About.ProductID)
			|| FPlatformProcess::IsApplicationRunning(TEXT("DS4Windows.exe")))
		{
			return nullptr;
		}
		TSharedPtr<FPad> New = MakeShared<FPad>();
		New->Path = Path;
		New->Kind = Kind;
		New->bBluetooth = Path.Contains(TEXT("{00001124-"));  // what Windows calls HID over Bluetooth
		if (New->bBluetooth)
		{
			// Until it's asked for this, all it sends is sticks and buttons, and it won't rumble.
			HANDLE Plain = CreateFileW(*Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
			if (Plain != INVALID_HANDLE_VALUE)
			{
				TArray<uint8> Feature;
				Feature.SetNumZeroed(FMath::Max<int32>(Can.FeatureReportByteLength, int32(dh::port::full_reports(Kind).size)));
				Feature[0] = dh::port::full_reports(Kind).number;
				HidD_GetFeature(Plain, Feature.GetData(), Feature.Num());
				CloseHandle(Plain);
			}
		}
		New->Device = CreateFileW(*Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
		if (New->Device == INVALID_HANDLE_VALUE)
		{
			return nullptr;  // somebody has it for themselves
		}
		HidD_SetNumInputBuffers(New->Device, 64);
		New->In.SetNumZeroed(Can.InputReportByteLength);
		New->Out.SetNumZeroed(Can.OutputReportByteLength);
		New->Reading.hEvent = CreateEventW(nullptr, 1, 0, nullptr);
		New->Writing.hEvent = CreateEventW(nullptr, 1, 0, nullptr);
		return New;
	}

	TArray<TSharedPtr<FPad>> Find(const TSet<FString>& Known)
	{
		TArray<TSharedPtr<FPad>> New;
		GUID Hid;
		HidD_GetHidGuid(&Hid);
		HDEVINFO All = SetupDiGetClassDevsW(&Hid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
		if (All == INVALID_HANDLE_VALUE)
		{
			return New;
		}
		SP_DEVICE_INTERFACE_DATA Each{};
		Each.cbSize = sizeof(Each);
		for (DWORD i = 0; SetupDiEnumDeviceInterfaces(All, nullptr, &Hid, i, &Each); ++i)
		{
			alignas(SP_DEVICE_INTERFACE_DETAIL_DATA_W) uint8 Room[2048];
			SP_DEVICE_INTERFACE_DETAIL_DATA_W* Detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(Room);
			Detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
			if (!SetupDiGetDeviceInterfaceDetailW(All, &Each, Detail, sizeof(Room), nullptr, nullptr))
			{
				continue;
			}
			const FString Path = Detail->DevicePath;
			if (Path.Contains(TEXT("054c")) && !Known.Contains(Path))
			{
				if (TSharedPtr<FPad> Pad = Open(Path))
				{
					New.Add(Pad);
				}
			}
		}
		SetupDiDestroyDeviceInfoList(All);
		return New;
	}

	class FDHGamepads : public IInputDevice
	{
	public:
		explicit FDHGamepads(const TSharedRef<FGenericApplicationMessageHandler>& InHandler) : Handler(InHandler) { Only = this; }
		virtual ~FDHGamepads() override
		{
			if (Looking.IsValid())
			{
				Looking.Wait();
			}
			Only = nullptr;
		}

		virtual void Tick(float) override {}
		virtual void SetMessageHandler(const TSharedRef<FGenericApplicationMessageHandler>& InHandler) override { Handler = InHandler; }
		virtual bool Exec(UWorld*, const TCHAR*, FOutputDevice&) override { return false; }
		virtual bool IsGamepadAttached() const override { return !Pads.IsEmpty(); }

		virtual void SetChannelValue(int32, FForceFeedbackChannelType Channel, float Value) override
		{
			const bool bHeavy = Channel == FForceFeedbackChannelType::LEFT_LARGE || Channel == FForceFeedbackChannelType::RIGHT_LARGE;
			(bHeavy ? Heavy : Light) = Value;
		}
		virtual void SetChannelValues(int32, const FForceFeedbackValues& Values) override
		{
			Heavy = FMath::Max(Values.LeftLarge, Values.RightLarge);
			Light = FMath::Max(Values.LeftSmall, Values.RightSmall);
		}

		virtual void SendControllerEvents() override
		{
			const double Now = FPlatformTime::Seconds();
			if (Looking.IsValid() && Looking.IsReady())
			{
				for (const TSharedPtr<FPad>& New : Looking.Consume())
				{
					Welcome(New);
				}
				LookAt = Now + LookEvery;
			}
			if (!Looking.IsValid() && Now >= LookAt)
			{
				TSet<FString> Known;
				for (const TSharedPtr<FPad>& Each : Pads)
				{
					Known.Add(Each->Path);
				}
				Looking = Async(EAsyncExecution::ThreadPool, [Known = MoveTemp(Known)] { return Find(Known); });
			}
			const TSharedPtr<FPad>* Last = nullptr;
			for (const TSharedPtr<FPad>& Each : Pads)
			{
				Read(*Each, Now);
				Last = !Last || Each->UsedAt > (*Last)->UsedAt ? &Each : Last;
			}
			for (const TSharedPtr<FPad>& Each : Pads)
			{
				const bool bIt = &Each == Last && Now - Each->UsedAt < RumblesFor;
				Rumble(*Each, bIt ? Heavy : 0.0f, bIt ? Light : 0.0f, Now);
			}
			for (int32 i = Pads.Num() - 1; i >= 0; --i)
			{
				if (Pads[i]->bGone)
				{
					Farewell(*Pads[i], Now);
					Pads.RemoveAt(i);
				}
			}
		}

		PadKind Kind(double Within) const
		{
			const double Now = FPlatformTime::Seconds();
			for (const TSharedPtr<FPad>& Each : Pads)
			{
				if (Now - Each->UsedAt < Within)
				{
					return Each->Kind;
				}
			}
			return PadKind::None;
		}

		static inline FDHGamepads* Only = nullptr;
		int32 Heard = 0;

	private:
		void Welcome(const TSharedPtr<FPad>& New)
		{
			IPlatformInputDeviceMapper& Mapper = IPlatformInputDeviceMapper::Get();
			New->Id = Mapper.AllocateNewInputDeviceId();
			Mapper.Internal_MapInputDeviceToUser(New->Id, Mapper.GetPrimaryPlatformUser(), EInputDeviceConnectionState::Connected);
			Pads.Add(New);
			Ask(*New);
			UE_LOG(LogDemolitionHill, Display, TEXT("Gamepad: %s by %s"), Named(New->Kind), New->bBluetooth ? TEXT("Bluetooth") : TEXT("cable"));
		}
		void Farewell(FPad& Pad, double Now)
		{
			Tell(Pad, PadNow(), Now);  // nothing stays pressed
			IPlatformInputDeviceMapper::Get().Internal_SetInputDeviceConnectionState(Pad.Id, EInputDeviceConnectionState::Disconnected);
			UE_LOG(LogDemolitionHill, Display, TEXT("Gamepad: the %s is gone"), Named(Pad.Kind));
		}
		static const TCHAR* Named(PadKind Kind) { return Kind == PadKind::DualSense ? TEXT("DualSense") : TEXT("DualShock 4"); }

		static void Ask(FPad& Pad)
		{
			ResetEvent(Pad.Reading.hEvent);
			Pad.bReading = ReadFile(Pad.Device, Pad.In.GetData(), Pad.In.Num(), nullptr, &Pad.Reading) || GetLastError() == ERROR_IO_PENDING;
			Pad.bGone |= !Pad.bReading;
		}

		void Read(FPad& Pad, double Now)
		{
			// All that came since the last frame, so that no press is missed; Windows keeps the last 64.
			for (int32 i = 0; i < 64 && !Pad.bGone; ++i)
			{
				DWORD Bytes = 0;
				if (!GetOverlappedResult(Pad.Device, &Pad.Reading, &Bytes, 0))
				{
					if (GetLastError() != ERROR_IO_INCOMPLETE)
					{
						Pad.bReading = false;
						Pad.bGone = true;
					}
					break;
				}
				PadNow New;
				if (dh::port::read_pad(Pad.Kind, Pad.bBluetooth, Pad.In.GetData(), Bytes, New))
				{
					++Heard;
					Tell(Pad, New, Now);
				}
				Ask(Pad);
			}
			FInputDeviceScope Scope(this, TEXT("DHGamepads"), Pad.Id.GetId(), Named(Pad.Kind));
			for (int32 i = 0; i < ButtonCount; ++i)
			{
				if (Pad.Now.down(PadButton(i)) && Now >= Pad.RepeatAt[i])
				{
					Handler->OnControllerButtonPressed(NameOf(i), User(), Pad.Id, true);
					Pad.RepeatAt[i] = Now + NextRepeat;
				}
			}
		}

		void Tell(FPad& Pad, const PadNow& New, double Now)
		{
			FInputDeviceScope Scope(this, TEXT("DHGamepads"), Pad.Id.GetId(), Named(Pad.Kind));
			const auto Axis = [&](const FGamepadKeyNames::Type& Name, float Was, float Is) {
				if (Was != Is)
				{
					Handler->OnControllerAnalog(Name, User(), Pad.Id, Is);
				}
			};
			Axis(FGamepadKeyNames::LeftAnalogX, Pad.Now.left_x, New.left_x);
			Axis(FGamepadKeyNames::LeftAnalogY, Pad.Now.left_y, New.left_y);
			Axis(FGamepadKeyNames::RightAnalogX, Pad.Now.right_x, New.right_x);
			Axis(FGamepadKeyNames::RightAnalogY, Pad.Now.right_y, New.right_y);
			Axis(FGamepadKeyNames::LeftTriggerAnalog, Pad.Now.left_trigger, New.left_trigger);
			Axis(FGamepadKeyNames::RightTriggerAnalog, Pad.Now.right_trigger, New.right_trigger);
			if (New.buttons != 0 || FMath::Max(FMath::Max(FMath::Abs(New.left_x), FMath::Abs(New.left_y)), FMath::Max(FMath::Abs(New.right_x), FMath::Abs(New.right_y))) > StickMoved)
			{
				Pad.UsedAt = Now;
			}
			const uint32 Before = Pad.Now.buttons;
			Pad.Now = New;
			for (int32 i = 0; i < ButtonCount; ++i)
			{
				const bool bIs = New.down(PadButton(i));
				if (bIs == ((Before >> i & 1u) != 0))
				{
					continue;
				}
				if (bIs)
				{
					Pad.RepeatAt[i] = Now + FirstRepeat;
					Handler->OnControllerButtonPressed(NameOf(i), User(), Pad.Id, false);
				}
				else
				{
					Handler->OnControllerButtonReleased(NameOf(i), User(), Pad.Id, false);
				}
			}
		}

		static void Rumble(FPad& Pad, float Heavy, float Light, double Now)
		{
			const uint8 NewHeavy = uint8(FMath::RoundToInt(FMath::Clamp(Heavy, 0.0f, 1.0f) * 255.0f)), NewLight = uint8(FMath::RoundToInt(FMath::Clamp(Light, 0.0f, 1.0f) * 255.0f));
			DWORD Bytes = 0;
			if (Pad.bWriting && (GetOverlappedResult(Pad.Device, &Pad.Writing, &Bytes, 0) || GetLastError() != ERROR_IO_INCOMPLETE))
			{
				Pad.bWriting = false;
			}
			const bool bNew = NewHeavy != Pad.SentHeavy || NewLight != Pad.SentLight;
			const bool bAgain = (NewHeavy | NewLight) != 0 && Now - Pad.SentAt > RumbleAgain;
			// Bluetooth can't keep up with every frame.
			const bool bEnough = Now - Pad.SentAt > (Pad.bBluetooth ? 0.03 : 0.008);
			if (Pad.bGone || Pad.bWriting || !(bNew || bAgain) || !bEnough || Pad.Out.IsEmpty())
			{
				return;
			}
			const std::vector<uint8> Report = dh::port::rumble_report(Pad.Kind, Pad.bBluetooth, NewHeavy / 255.0, NewLight / 255.0, Pad.Sent++);
			// Windows wants the longest there is, whichever it is.
			FMemory::Memzero(Pad.Out.GetData(), Pad.Out.Num());
			FMemory::Memcpy(Pad.Out.GetData(), Report.data(), FMath::Min<SIZE_T>(Report.size(), Pad.Out.Num()));
			ResetEvent(Pad.Writing.hEvent);
			Pad.bWriting = WriteFile(Pad.Device, Pad.Out.GetData(), Pad.Out.Num(), nullptr, &Pad.Writing) || GetLastError() == ERROR_IO_PENDING;
			Pad.SentHeavy = NewHeavy;
			Pad.SentLight = NewLight;
			Pad.SentAt = Now;
		}

		static FPlatformUserId User() { return IPlatformInputDeviceMapper::Get().GetPrimaryPlatformUser(); }

		TSharedRef<FGenericApplicationMessageHandler> Handler;
		TArray<TSharedPtr<FPad>> Pads;
		TFuture<TArray<TSharedPtr<FPad>>> Looking;
		double LookAt = 0.0;
		float Heavy = 0.0f, Light = 0.0f;
	};

	class FDHGamepadMaker : public IInputDeviceModule
	{
	public:
		virtual TSharedPtr<IInputDevice> CreateInputDevice(const TSharedRef<FGenericApplicationMessageHandler>& Handler) override { return MakeShared<FDHGamepads>(Handler); }
	};
	FDHGamepadMaker Maker;
}

void DHGamepad::Register() { IModularFeatures::Get().RegisterModularFeature(IInputDeviceModule::GetModularFeatureName(), &Maker); }
void DHGamepad::Unregister() { IModularFeatures::Get().UnregisterModularFeature(IInputDeviceModule::GetModularFeatureName(), &Maker); }
PadKind DHGamepad::InUse() { return FDHGamepads::Only ? FDHGamepads::Only->Kind(JustNow) : PadKind::None; }
PadKind DHGamepad::Attached() { return FDHGamepads::Only ? FDHGamepads::Only->Kind(1e30) : PadKind::None; }
int32 DHGamepad::Heard() { return FDHGamepads::Only ? FDHGamepads::Only->Heard : 0; }

#else

// Everywhere else the system sees to them.
void DHGamepad::Register() {}
void DHGamepad::Unregister() {}
dh::port::PadKind DHGamepad::InUse() { return dh::port::PadKind::None; }
dh::port::PadKind DHGamepad::Attached() { return dh::port::PadKind::None; }
int32 DHGamepad::Heard() { return 0; }

#endif
