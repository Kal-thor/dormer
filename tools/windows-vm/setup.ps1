# Dormer Windows dev VM, first logon (run by autounattend.xml): OpenSSH server with key login, no sleep or lock.
# Log: C:\dormer-setup.log. create-vm.sh replaces @SSH_PUBKEY@ with the host's public key.
# OpenSSH comes from Microsoft's Win32-OpenSSH MSI on GitHub: Add-WindowsCapability OpenSSH.Server can sit on
# Windows Update for over half an hour on a fresh install.
Start-Transcript -Path C:\dormer-setup.log -Append
$ErrorActionPreference = 'Continue'
$ProgressPreference = 'SilentlyContinue'
New-Item -ItemType Directory -Force C:\dl | Out-Null

Get-NetConnectionProfile | Set-NetConnectionProfile -NetworkCategory Private
powercfg /change standby-timeout-ac 0
powercfg /change monitor-timeout-ac 0
powercfg /change hibernate-timeout-ac 0
reg add "HKLM\SOFTWARE\Policies\Microsoft\Windows\Personalization" /v NoLockScreen /t REG_DWORD /d 1 /f
reg add "HKCU\Control Panel\Desktop" /v ScreenSaveActive /t REG_SZ /d 0 /f

for ($i = 0; $i -lt 20 -and -not (Test-Path C:\dl\openssh.msi); $i++) {
    try {
        Invoke-WebRequest -UseBasicParsing -Uri 'https://github.com/PowerShell/Win32-OpenSSH/releases/download/10.4.0.0p1-Preview/OpenSSH-Win64-v10.4.0.0.msi' -OutFile C:\dl\openssh.msi
    } catch { Start-Sleep -Seconds 10 }
}
Start-Process msiexec.exe -Wait -ArgumentList '/i', 'C:\dl\openssh.msi', '/qn', 'ADDLOCAL=Server,Client'
Set-Service -Name sshd -StartupType Automatic
Start-Service sshd
if (-not (Get-NetFirewallRule -Name 'Dormer-SSH-In' -ErrorAction SilentlyContinue)) {
    New-NetFirewallRule -Name 'Dormer-SSH-In' -DisplayName 'OpenSSH Server (Dormer VM)' -Enabled True -Direction Inbound -Protocol TCP -Action Allow -LocalPort 22
}
New-ItemProperty -Path 'HKLM:\SOFTWARE\OpenSSH' -Name DefaultShell -Value 'C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe' -PropertyType String -Force

# Admin accounts read administrators_authorized_keys, which must be writable by Administrators/SYSTEM only.
$keyFile = 'C:\ProgramData\ssh\administrators_authorized_keys'
Set-Content -Path $keyFile -Value '@SSH_PUBKEY@' -Encoding ascii
icacls.exe $keyFile /inheritance:r /grant 'Administrators:F' /grant 'SYSTEM:F'
Restart-Service sshd

Set-Content -Path C:\dormer-setup.done -Value (Get-Date)
Stop-Transcript
