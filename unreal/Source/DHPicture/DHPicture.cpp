// SPDX-License-Identifier: GPL-3.0-or-later
#include "DHPicture.h"

#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ShaderCore.h"

#if DH_FSR
#include "GlobalShader.h"
#include "HAL/PlatformProcess.h"
#include "Misc/CoreDelegates.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "ShaderParameterStruct.h"
#include "TemporalUpscaler.h"

#include "ID3D12DynamicRHI.h"
#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include "api/include/ffx_api.h"
#include "api/include/dx12/ffx_api_dx12.h"
#include "upscalers/include/ffx_upscale.h"
#include "antilag2/ffx_antilag2_dx12.h"
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogDHPicture, Log, All);

class FDHPictureModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		AddShaderSourceDirectoryMapping(TEXT("/DemolitionHill"), FPaths::Combine(FPaths::ProjectDir(), TEXT("Shaders")));
	}
};
IMPLEMENT_MODULE(FDHPictureModule, DHPicture);

#if DH_FSR

namespace
{
	using UE::Renderer::Private::ITemporalUpscaler;

	const TCHAR* const UpscalerName = TEXT("DHFsr");
	constexpr float MostUpscaling = 3.0f;  // each way; FSR's "ultra performance"
	constexpr uint64 FramesInFlight = 8;  // more than Unreal ever has

	std::atomic<int64> Frames{0};
	std::atomic<uint32> Failed{0};  // the first error, if any

	/** AMD's loader, which finds the version that suits the card. */
	struct FLibrary
	{
		PfnFfxCreateContext Create = nullptr;
		PfnFfxDestroyContext Destroy = nullptr;
		PfnFfxQuery Query = nullptr;
		PfnFfxDispatch Dispatch = nullptr;
		FString Version;

		FLibrary()
		{
			if (!IsRHID3D12() || GMaxRHIFeatureLevel < ERHIFeatureLevel::SM6)
			{
				return;
			}
			const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Binaries/Win64"));
			// The loader looks for this one by its name alone, so it has to be there before.
			void* const Upscaler = FPlatformProcess::GetDllHandle(*(Folder / TEXT("amd_fidelityfx_upscaler_dx12.dll")));
			void* const Loader = Upscaler ? FPlatformProcess::GetDllHandle(*(Folder / TEXT("amd_fidelityfx_loader_dx12.dll"))) : nullptr;
			if (!Loader)
			{
				UE_LOG(LogDHPicture, Display, TEXT("No FSR: its libraries aren't in %s"), *Folder);
				return;
			}
			Create = PfnFfxCreateContext(FPlatformProcess::GetDllExport(Loader, TEXT("ffxCreateContext")));
			Destroy = PfnFfxDestroyContext(FPlatformProcess::GetDllExport(Loader, TEXT("ffxDestroyContext")));
			Query = PfnFfxQuery(FPlatformProcess::GetDllExport(Loader, TEXT("ffxQuery")));
			Dispatch = PfnFfxDispatch(FPlatformProcess::GetDllExport(Loader, TEXT("ffxDispatch")));
			if (!Create || !Destroy || !Query || !Dispatch)
			{
				return;
			}
			// The first is the one it takes by itself.
			uint64_t Count = 8;
			uint64_t Ids[8] = {};
			const char* Names[8] = {};
			ffxQueryDescGetVersions Ask = {};
			Ask.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
			Ask.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
			Ask.device = GetID3D12DynamicRHI()->RHIGetDevice(0);
			Ask.outputCount = &Count;
			Ask.versionIds = Ids;
			Ask.versionNames = Names;
			const ffxReturnCode_t Said = Query(nullptr, &Ask.header);
			for (uint64_t i = 0; Said == FFX_API_RETURN_OK && i < Count && i < 8; ++i)
			{
				UE_LOG(LogDHPicture, Display, TEXT("FSR to be had: %s"), Names[i] ? ANSI_TO_TCHAR(Names[i]) : TEXT("?"));
			}
			if (Said == FFX_API_RETURN_OK && Count > 0 && Names[0])
			{
				Version = ANSI_TO_TCHAR(Names[0]);
			}
			else
			{
				UE_LOG(LogDHPicture, Display, TEXT("No FSR on this card (%u)"), Said);
			}
		}
	};
	const FLibrary& Library()
	{
		static const FLibrary It;
		return It;
	}

	/** FSR's own memory of the picture. Made on the rendering thread, and gone once the card is through with it. */
	class FContext
	{
	public:
		FContext(FIntPoint InDrawn, FIntPoint InShown) : Drawn(InDrawn), Shown(InShown)
		{
			ffxCreateBackendDX12Desc Card = {};
			Card.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
			Card.device = GetID3D12DynamicRHI()->RHIGetDevice(0);
			ffxCreateContextDescUpscaleVersion Built = {};
			Built.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION;
			Built.header.pNext = &Card.header;
			Built.version = FFX_UPSCALER_VERSION;
			ffxCreateContextDescUpscale Desc = {};
			Desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
			Desc.header.pNext = &Built.header;
			Desc.flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_DEPTH_INVERTED | FFX_UPSCALE_ENABLE_DEPTH_INFINITE | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE | FFX_UPSCALE_ENABLE_DYNAMIC_RESOLUTION;
			Desc.maxRenderSize = {uint32_t(Drawn.X), uint32_t(Drawn.Y)};
			Desc.maxUpscaleSize = {uint32_t(Shown.X), uint32_t(Shown.Y)};
			Desc.fpMessage = [](uint32_t Kind, const wchar_t* Text) {
				UE_LOG(LogDHPicture, Warning, TEXT("FSR: %s"), Text);
			};
			const ffxReturnCode_t Said = Library().Create(&Handle, &Desc.header, nullptr);
			if (Said != FFX_API_RETURN_OK)
			{
				Handle = nullptr;
				Failed = Said;
				UE_LOG(LogDHPicture, Error, TEXT("FSR can't start (%u)"), Said);
				return;
			}
			ffxQueryGetProviderVersion Ask = {};
			Ask.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
			if (Library().Query(&Handle, &Ask.header) == FFX_API_RETURN_OK && Ask.versionName)
			{
				UE_LOG(LogDHPicture, Display, TEXT("FSR %s: %dx%d to %dx%d"), ANSI_TO_TCHAR(Ask.versionName), Drawn.X, Drawn.Y, Shown.X, Shown.Y);
			}
		}
		~FContext()
		{
			if (Handle)
			{
				Library().Destroy(&Handle, nullptr);
			}
		}
		UE_NONCOPYABLE(FContext);

		ffxContext Handle = nullptr;
		const FIntPoint Drawn;  // at most
		const FIntPoint Shown;
	};

	// The rendering thread's.
	TSharedPtr<FContext> Current;
	TArray<TPair<uint64, TSharedPtr<FContext>>> Retired;  // and since which frame

	class FDHFsrInputsCS : public FGlobalShader
	{
		DECLARE_GLOBAL_SHADER(FDHFsrInputsCS);
		SHADER_USE_PARAMETER_STRUCT(FDHFsrInputsCS, FGlobalShader);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
			SHADER_PARAMETER_RDG_TEXTURE(Texture2D, ColorTexture)
			SHADER_PARAMETER_RDG_TEXTURE(Texture2D, DepthTexture)
			SHADER_PARAMETER_RDG_TEXTURE(Texture2D, VelocityTexture)
			SHADER_PARAMETER(FIntPoint, ColorFrom)
			SHADER_PARAMETER(FIntPoint, DepthFrom)
			SHADER_PARAMETER(FIntPoint, VelocityFrom)
			SHADER_PARAMETER(FUintVector2, Size)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, ColorOut)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float>, DepthOut)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float2>, MotionOut)
		END_SHADER_PARAMETER_STRUCT()

	public:
		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsPCPlatform(Parameters.Platform) && IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
		}
		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& Environment)
		{
			FGlobalShader::ModifyCompilationEnvironment(Parameters, Environment);
			Environment.SetDefine(TEXT("THREADGROUP_SIZE"), 8);
		}
	};
	IMPLEMENT_GLOBAL_SHADER(FDHFsrInputsCS, "/DemolitionHill/FsrInputs.usf", "MainCS", SF_Compute);

	BEGIN_SHADER_PARAMETER_STRUCT(FFsrPass, )
		RDG_TEXTURE_ACCESS(Color, ERHIAccess::SRVCompute)
		RDG_TEXTURE_ACCESS(Depth, ERHIAccess::SRVCompute)
		RDG_TEXTURE_ACCESS(Motion, ERHIAccess::SRVCompute)
		RDG_TEXTURE_ACCESS(Output, ERHIAccess::UAVCompute)
	END_SHADER_PARAMETER_STRUCT()

	/** Unreal gives it back with the next frame of the same view; what's remembered is in the context. */
	class FHistory : public ITemporalUpscaler::IHistory, public TRefCountingMixin<FHistory>
	{
	public:
		explicit FHistory(TSharedPtr<FContext> InOf) : Of(MoveTemp(InOf)) {}
		virtual const TCHAR* GetDebugName() const override { return UpscalerName; }
		virtual uint64 GetGPUSizeBytes() const override { return 0; }
		virtual void AddRef() const override { TRefCountingMixin<FHistory>::AddRef(); }
		virtual FReturnedRefCountValue Release() const override { return TRefCountingMixin<FHistory>::Release(); }
		virtual FReturnedRefCountValue GetRefCount() const override { return TRefCountingMixin<FHistory>::GetRefCount(); }

		const TWeakPtr<FContext> Of;
	};

	class FUpscaler : public ITemporalUpscaler
	{
	public:
		explicit FUpscaler(float InSharpness) : Sharpness(InSharpness) {}
		virtual const TCHAR* GetDebugName() const override { return UpscalerName; }
		virtual float GetMinUpsampleResolutionFraction() const override { return 1.0f / MostUpscaling; }
		virtual float GetMaxUpsampleResolutionFraction() const override { return 1.0f; }
		virtual ITemporalUpscaler* Fork_GameThread(const FSceneViewFamily&) const override { return new FUpscaler(Sharpness); }

		virtual FOutputs AddPasses(FRDGBuilder& GraphBuilder, const FSceneView& View, const FInputs& Inputs) const override
		{
			const uint64 Now = GFrameCounterRenderThread;
			Retired.RemoveAll([Now](const TPair<uint64, TSharedPtr<FContext>>& Old) { return Now > Old.Key + FramesInFlight; });

			const FIntPoint Drawn = Inputs.SceneColor.ViewRect.Size();
			const FIntPoint Shown = Inputs.OutputViewRect.Size();
			// Room for a larger picture than this one's costs memory, so only while the size changes by itself.
			if (!Current || Current->Shown != Shown || Drawn.X > Current->Drawn.X || Drawn.Y > Current->Drawn.Y || (Current->Drawn != Drawn && Current->Drawn != Shown))
			{
				const bool bVaries = Current && Current->Shown == Shown && Current->Drawn != Drawn;
				if (Current)
				{
					Retired.Emplace(Now, MoveTemp(Current));
				}
				Current = MakeShared<FContext>(bVaries ? Shown : Drawn, Shown);
			}
			const TSharedPtr<FContext> Context = Current;
			const FIntPoint Room = Context->Drawn;

			const auto Make = [&](FIntPoint Extent, EPixelFormat Format, const TCHAR* Name) {
				return GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(Extent, Format, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV), Name);
			};
			FRDGTextureRef Output = Make(Shown, PF_FloatRGBA, TEXT("DHFsr.Output"));
			FFsrPass* Pass = GraphBuilder.AllocParameters<FFsrPass>();
			Pass->Color = Make(Room, PF_FloatRGBA, TEXT("DHFsr.Color"));
			Pass->Depth = Make(Room, PF_R32_FLOAT, TEXT("DHFsr.Depth"));
			Pass->Motion = Make(Room, PF_G16R16F, TEXT("DHFsr.Motion"));
			Pass->Output = Output;
			{
				FDHFsrInputsCS::FParameters* Parameters = GraphBuilder.AllocParameters<FDHFsrInputsCS::FParameters>();
				Parameters->View = View.ViewUniformBuffer;
				Parameters->ColorTexture = Inputs.SceneColor.Texture;
				Parameters->DepthTexture = Inputs.SceneDepth.Texture;
				Parameters->VelocityTexture = Inputs.SceneVelocity.Texture;
				Parameters->ColorFrom = Inputs.SceneColor.ViewRect.Min;
				Parameters->DepthFrom = Inputs.SceneDepth.ViewRect.Min;
				Parameters->VelocityFrom = Inputs.SceneVelocity.ViewRect.Min;
				Parameters->Size = FUintVector2(Drawn.X, Drawn.Y);
				Parameters->ColorOut = GraphBuilder.CreateUAV(Pass->Color.GetTexture());
				Parameters->DepthOut = GraphBuilder.CreateUAV(Pass->Depth.GetTexture());
				Parameters->MotionOut = GraphBuilder.CreateUAV(Pass->Motion.GetTexture());
				const TShaderMapRef<FDHFsrInputsCS> Shader(GetGlobalShaderMap(View.GetFeatureLevel()));
				FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("DHFsr inputs %dx%d", Drawn.X, Drawn.Y), Shader, Parameters, FComputeShaderUtils::GetGroupCount(Drawn, 8));
			}

			ffxDispatchDescUpscale Desc = {};
			Desc.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
			Desc.jitterOffset = {Inputs.TemporalJitterPixels.X, Inputs.TemporalJitterPixels.Y};
			Desc.motionVectorScale = {float(Drawn.X), float(Drawn.Y)};
			Desc.renderSize = {uint32_t(Drawn.X), uint32_t(Drawn.Y)};
			Desc.upscaleSize = {uint32_t(Shown.X), uint32_t(Shown.Y)};
			Desc.enableSharpening = Sharpness > 0.0f;
			Desc.sharpness = Sharpness;
			Desc.frameTimeDelta = FMath::Clamp(View.Family->Time.GetDeltaRealTimeSeconds() * 1000.0f, 1.0f, 100.0f);
			Desc.preExposure = Inputs.PreExposure;
			const FHistory* Before = static_cast<const FHistory*>(Inputs.PrevHistory.GetReference());
			Desc.reset = View.bCameraCut || !Before || Before->Of.Pin() != Context;
			// Far and near change places, as they do in Unreal's depth.
			Desc.cameraNear = FLT_MAX;
			Desc.cameraFar = View.NearClippingDistance;
			Desc.cameraFovAngleVertical = float(View.ViewMatrices.ComputeHalfFieldOfViewPerAxis().Y) * 2.0f;
			Desc.viewSpaceToMetersFactor = 0.01f;

			GraphBuilder.AddPass(RDG_EVENT_NAME("DHFsr %dx%d to %dx%d", Drawn.X, Drawn.Y, Shown.X, Shown.Y), Pass, ERDGPassFlags::Compute | ERDGPassFlags::NeverCull, [Pass, Desc, Context](FRHICommandListImmediate& RHICmdList) {
				if (!Context->Handle)
				{
					return;
				}
				FRHITexture* const Color = Pass->Color->GetRHI();
				FRHITexture* const Depth = Pass->Depth->GetRHI();
				FRHITexture* const Motion = Pass->Motion->GetRHI();
				FRHITexture* const Output = Pass->Output->GetRHI();
				RHICmdList.EnqueueLambda([=](FRHICommandListImmediate& Executing) {
					ID3D12DynamicRHI* const RHI = GetID3D12DynamicRHI();
					RHI->RHIFlushResourceBarriers(Executing, 0);
					ID3D12GraphicsCommandList* const List = RHI->RHIGetGraphicsCommandList(Executing, 0);
					ffxDispatchDescUpscale Filled = Desc;
					Filled.commandList = List;
					Filled.color = ffxApiGetResourceDX12(RHI->RHIGetResource(Color), FFX_API_RESOURCE_STATE_COMPUTE_READ);
					Filled.depth = ffxApiGetResourceDX12(RHI->RHIGetResource(Depth), FFX_API_RESOURCE_STATE_COMPUTE_READ);
					Filled.motionVectors = ffxApiGetResourceDX12(RHI->RHIGetResource(Motion), FFX_API_RESOURCE_STATE_COMPUTE_READ);
					Filled.output = ffxApiGetResourceDX12(RHI->RHIGetResource(Output), FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
					const ffxReturnCode_t Said = Library().Dispatch(&Context->Handle, &Filled.header);
					RHI->RHIFinishExternalComputeWork(Executing, 0, List);
					if (Said == FFX_API_RETURN_OK)
					{
						++Frames;
					}
					else if (Failed.exchange(Said) == 0)
					{
						UE_LOG(LogDHPicture, Error, TEXT("FSR can't make the picture (%u)"), Said);
					}
				});
			});

			FOutputs Outputs;
			Outputs.FullRes = FScreenPassTexture(Output, Inputs.OutputViewRect);
			Outputs.NewHistory = MakeRefCount<FHistory>(Context);
			return Outputs;
		}

	private:
		const float Sharpness;
	};

	/** Puts it in, frame by frame. */
	class FViews : public FSceneViewExtensionBase
	{
	public:
		FViews(const FAutoRegister& Register) : FSceneViewExtensionBase(Register) {}

		virtual void SetupViewFamily(FSceneViewFamily&) override {}
		virtual void SetupView(FSceneViewFamily&, FSceneView&) override {}
		virtual void BeginRenderViewFamily(FSceneViewFamily& Family) override
		{
			if (!bOn || Failed != 0 || Family.Views.Num() != 1 || Family.GetTemporalUpscalerInterface())
			{
				return;
			}
			const FSceneView* const View = Family.Views[0];
			if (View->State && !View->bIsSceneCapture && IsTemporalAccumulationBasedMethod(View->AntiAliasingMethod) && View->PrimaryScreenPercentageMethod == EPrimaryScreenPercentageMethod::TemporalUpscale)
			{
				Family.SetTemporalUpscalerInterface(new FUpscaler(Sharpness));
			}
		}

		bool bOn = false;
		float Sharpness = 0.0f;
	};
	TSharedPtr<FViews, ESPMode::ThreadSafe> Views;

	struct FAntiLag
	{
		AMD::AntiLag2DX12::Context Context;
		bool bThere = false;
		bool bOn = false;

		FAntiLag()
		{
			if (IsRHID3D12() && IsRHIDeviceAMD())
			{
				const HRESULT Said = AMD::AntiLag2DX12::Initialize(&Context, GetID3D12DynamicRHI()->RHIGetDevice(0));
				bThere = Said == S_OK;
				UE_LOG(LogDHPicture, Display, TEXT("Anti-Lag 2: %s (0x%08x)"), bThere ? TEXT("there") : TEXT("not here"), uint32(Said));
			}
			if (bThere)
			{
				FCoreDelegates::OnSamplingInput.AddLambda([this] { AMD::AntiLag2DX12::Update(&Context, bOn, 0); });
			}
		}
	};
	FAntiLag& AntiLag()
	{
		static FAntiLag It;
		return It;
	}
}

FString DHPicture::Fsr()
{
	return Library().Version.IsEmpty() ? FString() : TEXT("FSR ") + Library().Version;
}

void DHPicture::UseFsr(bool bOn, float Sharpness)
{
	bOn &= !Fsr().IsEmpty();
	if (!Views)
	{
		if (!bOn)
		{
			return;
		}
		Views = FSceneViewExtensions::NewExtension<FViews>();
		FCoreDelegates::OnEnginePreExit.AddLambda([] {
			Views.Reset();
			FlushRenderingCommands();
			ENQUEUE_RENDER_COMMAND(DHFsrEnd)([](FRHICommandListImmediate& RHICmdList) {
				RHICmdList.SubmitAndBlockUntilGPUIdle();
				Current.Reset();
				Retired.Empty();
			});
			FlushRenderingCommands();
		});
	}
	if (Views->bOn && !bOn)
	{
		ENQUEUE_RENDER_COMMAND(DHFsrOff)([](FRHICommandListImmediate&) {
			if (Current)
			{
				Retired.Emplace(GFrameCounterRenderThread, MoveTemp(Current));
			}
		});
	}
	Views->bOn = bOn;
	Views->Sharpness = FMath::Clamp(Sharpness, 0.0f, 1.0f);
}

int64 DHPicture::FsrFrames()
{
	return Frames;
}

FString DHPicture::FsrTrouble()
{
	return Failed != 0 ? FString::Printf(TEXT("error %u"), uint32(Failed)) : FString();
}

bool DHPicture::HasAntiLag()
{
	return AntiLag().bThere;
}

void DHPicture::UseAntiLag(bool bOn)
{
	AntiLag().bOn = bOn;
}

#else

FString DHPicture::Fsr() { return FString(); }
void DHPicture::UseFsr(bool, float) {}
int64 DHPicture::FsrFrames() { return 0; }
FString DHPicture::FsrTrouble() { return FString(); }
bool DHPicture::HasAntiLag() { return false; }
void DHPicture::UseAntiLag(bool) {}

#endif
