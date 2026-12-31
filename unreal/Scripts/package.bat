@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem The game as a folder that runs without Unreal, on Windows and on a Steam Deck:
rem   package.bat "C:\path\to\UE_5.9" ["C:\path\to\put\it"]
rem It ends up in build\package\Windows unless told otherwise.
setlocal
if not exist "%~1\Engine\Build\BatchFiles\RunUAT.bat" (
	echo Say where Unreal is: package.bat "C:\path\to\UE_5.9"
	exit /b 1
)
for %%I in ("%~dp0..\..") do set "ROOT=%%~fI"
set "OUT=%~2"
if "%OUT%"=="" set "OUT=%ROOT%\build\package"

pushd "%ROOT%\unreal\Link"
where cargo >nul 2>nul
if errorlevel 1 (
	echo There's no cargo here: without a link library built earlier there'll be no joining by code.
) else (
	cargo build --release --locked --target-dir "%ROOT%\build\link" || (popd & exit /b 1)
)
popd

python "%ROOT%\unreal\Scripts\get_fsr.py" || echo Without AMD's files, or some fetched earlier, there'll be no FSR.

rem The art in the project is made out of Art and game/assets. Without this, what's
rem packed is whatever was made the last time.
call "%~1\Engine\Build\BatchFiles\Build.bat" DemolitionHillEditor Win64 Development -project="%ROOT%\unreal\DemolitionHill.uproject" || exit /b 1
"%~1\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%ROOT%\unreal\DemolitionHill.uproject" -run=pythonscript -script="%ROOT%\unreal\Scripts\import_art.py" -unattended -nosplash -AllowCommandletRendering || exit /b 1

call "%~1\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun -project="%ROOT%\unreal\DemolitionHill.uproject" -platform=Win64 -target=DemolitionHill -clientconfig=Shipping -build -cook -stage -pak -iostore -compressed -nodebuginfo -unattended -nop4 -utf8output -applocaldirectory="%~1\Engine\Binaries\ThirdParty\AppLocalDependencies" -stagingdirectory="%OUT%" || exit /b 1

copy /y "%ROOT%\LICENSE" "%OUT%\Windows\LICENSE.txt" >nul || exit /b 1
copy /y "%ROOT%\ASSETS.md" "%OUT%\Windows\ASSETS.md" >nul || exit /b 1
if exist "%ROOT%\build\fsr\LICENCE-fsr.md" copy /y "%ROOT%\build\fsr\LICENCE-*" "%OUT%\Windows\" >nul || exit /b 1
where cargo >nul 2>nul
if not errorlevel 1 python "%ROOT%\unreal\Link\licences.py" "%OUT%\Windows\LICENCES-link.txt" || exit /b 1
echo Done: "%OUT%\Windows\DemolitionHill.exe"
