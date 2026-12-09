# VS3_ARMY scenario (with VS_CLEAN=1): on the army screen each copy taps its hero
# slot, then a hero card (SC_CARDS="x,y;..." for host, guest, third, fourth).
# Shots at each step. Run with VS3_SAVE=sweep/save-unlocked.sav.
cards = [tuple(int(v) for v in c.split(",")) for c in
         os.environ.get("SC_CARDS", "125,20;153,20;181,20;209,20").split(";")]
for i, d in enumerate(ds):
    d.shot(os.path.join(OUT, "h0-%s-B.png" % NAMES[i]), "B")
    d.tap(45, 20)                      # the hero slot
    time.sleep(2)
    d.shot(os.path.join(OUT, "h1-%s-B.png" % NAMES[i]), "B")
    x, y = cards[i % len(cards)]
    d.tap(x, y)                        # a hero card
    time.sleep(3)
    d.shot(os.path.join(OUT, "h2-%s-B.png" % NAMES[i]), "B")
    d.shot(os.path.join(OUT, "h2-%s-A.png" % NAMES[i]), "A")
