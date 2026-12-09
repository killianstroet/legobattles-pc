# VS3_ARMY scenario: hero slot, a card, then the swap button (97,20).
cards = [(153, 20), (181, 20), (209, 20), (237, 20)]
for i, d in enumerate(ds):
    for k, (x, y) in enumerate([(45, 20), cards[i], (97, 20)]):
        d.tap(x, y)
        time.sleep(1.5)
        d.shot(os.path.join(OUT, "w%d-%s-B.png" % (k, NAMES[i])), "B")
    d.shot(os.path.join(OUT, "w-end-%s-A.png" % NAMES[i]), "A")
