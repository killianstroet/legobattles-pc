# VS3_AFTER scenario: 20 s into the match, every copy's whole window (the PC-side HUD).
time.sleep(20)
for i in range(len(NAMES)):
    subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                    os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                    "-ProcessId", str(procs[i].pid), "-Out", os.path.join(OUT, "hud-%s.png" % NAMES[i])])
print("hud shots taken", flush=True)
