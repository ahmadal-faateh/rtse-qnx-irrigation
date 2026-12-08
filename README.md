Smart Irrigation Controller (QNX SDP 8.0)

You need: QNX SDP 8.0 and a QNX virtual machine set to 1 CPU.

HOW TO RUN

1. Start the VM. Type ifconfig inside it to get its IP address.

2. Open PowerShell in this folder and run (use your VM's IP):

   .\scripts\deploy_run.ps1 -Ip (Insert your VM's IP)

   This builds the code, copies it to the VM, runs all the tests
   and saves the results in the traces folder.


RUN ONE AT A TIME (after step 2, inside the VM)

   cd /tmp
   ./edge_controller -b -t 30       baseline (with the problems)
   ./edge_controller -r -t 30       resolution (problems fixed)

   ./ipc_security_broker &          start this first for the test below
   ./telemetry_client -s            security tests


DASHBOARD (shows live data on Windows)

1. On Windows, open PowerShell in this folder and run:

   .\telemetry\host\dashboard.exe

   If dashboard.exe is not there, build it first (needs g++):

   g++ -O2 -static -o telemetry\host\dashboard.exe telemetry\host\dashboard.cpp -lws2_32

   If Windows asks about the firewall, click Allow.

2. Inside the VM, run these in order:

   cd /tmp
   ./ipc_security_broker &            
   ./telemetry_client > /dev/null &
   ./edge_controller -r -t 60

   Data lines will appear in the Windows window.
   Press Ctrl+C there to close the dashboard.

   The data is sent to 192.168.56.1. If your Windows host-only IP is
   different, use: ./telemetry_client -h YOUR_IP > /dev/null &


BUILD ONLY (Command Prompt)

   call %USERPROFILE%\qnx800\qnxsdp-env.bat
   make
