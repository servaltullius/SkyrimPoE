"""Verify actual panel quotes and reject stale prices across the level cutoff."""


def test_early_refund(preview_page):
    origin, c, js, wait, shot, errors = preview_page
    c("Page.addScriptToEvaluateOnNewDocument", source="""
        Object.defineProperty(window, 'poeUpdatePanel', {
            set(render) { this.drawPanel = s => { window.panel = JSON.parse(s); render(s); }; },
            get() { return this.drawPanel; }
        });
    """)
    for level, cost in [(10, 0), (11, 1)]:
        c("Page.navigate", url=f"{origin}/?game=poe2&level={level}")
        wait(f"window.panel?.exileLevel === {level}")
        js("window.poeCommand(JSON.stringify({op:'treeSelectClass',classContentId:'cls.Ranger'}))")
        js("window.poeCommand(JSON.stringify({op:'treeAllocatePath',nodes:[13828]}))")
        wait("window.panel.tree.allocatedNodes.includes(13828)")
        assert js("panel.tree.refundNodeCosts[13828]") == cost
        assert js("panel.tree.refundAllCost") == cost
        notice = js("document.querySelector('#tree-regret-pill').innerText")
        assert ("10레벨까지 무료" in notice) == (level == 10)
        shot(f"refund-{level}.png")
        for quote in (1 - cost, cost):
            js("window.poeCommand(JSON.stringify({op:'treeRefundNode',nodeId:13828,"
               f"expectedRegretCost:{quote}" + "}))")
            assert js("panel.tree.allocatedNodes.includes(13828)") == (quote != cost)
            assert js("panel.tree.regretOrbCount") == (100 - cost if quote == cost else 100)
    assert not errors
