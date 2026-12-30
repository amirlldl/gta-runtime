@echo off
setlocal
set "V=%ProgramFiles%\Oracle\VirtualBox\VBoxManage.exe"
set "ISO=%~dp0Astra-Geek-Git.iso"
set "DATA=%~dp0..\Astra-SA-AV.iso"
set "VBOX_USER_HOME=%LOCALAPPDATA%\AstraGeekGit\VBox"
set "M=Astra-Geek-Git"
if not exist "%V%" goto failed
if not exist "%ISO%" goto failed
if not exist "%DATA%" goto failed
if not exist "%VBOX_USER_HOME%" mkdir "%VBOX_USER_HOME%"
echo Downloading the verified gta-runtime source from GitHub...
set "PYTHON=python.exe"
"%PYTHON%" "%~dp0snapshot.py" || goto failed
echo Checking the local game DVD. This can take a minute...
"%SystemRoot%\System32\certutil.exe" -hashfile "%DATA%" SHA256 | "%SystemRoot%\System32\findstr.exe" /i /c:"2bf4fa18a08207e6a79280ca52b890dccb621254b41882c74726d0633ebb4228" >nul || goto failed
"%V%" showvminfo "%M%" >nul 2>nul
if not errorlevel 1 goto attach
"%V%" createvm --name "%M%" --basefolder "%VBOX_USER_HOME%" --register || goto failed
"%V%" modifyvm "%M%" --paravirtprovider minimal --graphicscontroller vboxvga --memory 3072 --firmware efi64 --boot1 dvd --boot2 none --boot3 none --boot4 none --nic1 none --audio-enabled on --audio-controller ac97 --audio-out on --audio-in off --usb-xhci on --keyboard usb --mouse ps2 || goto failed
"%V%" storagectl "%M%" --name IDE --add ide || goto failed
:attach
"%V%" storageattach "%M%" --storagectl IDE --port 0 --device 0 --type dvddrive --medium "%ISO%" || goto failed
"%V%" storageattach "%M%" --storagectl IDE --port 1 --device 0 --type dvddrive --medium "%DATA%" || goto failed
"%V%" storageattach "%M%" --storagectl IDE --port 1 --device 1 --type dvddrive --medium "%~dp0git-snapshot.iso" || goto failed
echo At the Geek prompt type git clone amirlldl/gta-runtime, then gta.
"%V%" startvm "%M%" --type gui || goto failed
exit /b 0
:failed
echo Check VirtualBox, both ISO files, and whether the VM is already running.
pause
exit /b 1
