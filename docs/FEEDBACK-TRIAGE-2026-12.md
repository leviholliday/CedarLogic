# Feedback triage, December 2026

Read on 2026-12-27 from the website's feedback store (Netlify Blobs store
`feedback`, keys `items/*`), read-only. Nothing in the store was changed.
The `survey` store was also checked: it holds no answers. Ids and short
summaries only; no names or addresses.

## Summary

| Type     | Count |
|----------|-------|
| Bug      | 0     |
| Idea     | 5     |
| Question | 0     |
| Praise   | 0     |
| Spam     | 0     |
| **All**  | **5** |

All five came from one install of the Linux app, version 4.1.1
(commit d2e97507, "Normal tester" channel), on Wayland with a dark theme.

There are no bug reports, so this round has no bug-fix PRs.

## Items

| Id | Date (UTC) | Platform / version | Summary | Type | Status |
|----|------------|--------------------|---------|------|--------|
| 20261218-200810-b3fc5c00 | 2026-12-18 | Linux 4.1.1 | Let people change the colours that mean High, Low, high impedance, unknown and conflict | Idea | Done: PR #53 (pick your own wire colours), PR #54 (a set per theme, colour-blind palette), PR #69 (repair for colours lost by Mac 4.1.3 build 1847) |
| 20261218-202239-1376f14d | 2026-12-18 | Linux 4.1.1 | Colours for other things (text, gates), per item or for all gates of one kind | Idea | Done: PR #55 (gate and label colours, saved in the circuit) |
| 20261221-163218-c63c3d3f | 2026-12-21 | Linux 4.1.1 | "Hardcore mode": start with only the NAND gate and build the rest | Idea | Done: PR #59 (NAND only / NOR only), PR #64 (NAND and NOR exercises as templates) |
| 20261221-163649-ff479f1c | 2026-12-21 | Linux 4.1.1 | Customisable side panel: move it, scale it, change the order, sort by name / inputs / kind | Idea | Mostly done: PR #58 (sort by name or inputs, category order, left or right). Scaling: the tile size setting already sizes the panel. "By kind" left out on purpose (the default order already groups by kind). See "For the owner" |
| 20261221-164040-ab672ac8 | 2026-12-21 | Linux 4.1.1 | (a) a search box for the menu commands; (b) autocorrect for text | Idea | (a) Done: PR #57 (Help > Search Commands on Windows and Linux), and on the Mac since (⌘K, beside the Help menu's own search). (b) Not worth doing: autocorrect would change labels such as Cin, D0 or Q' |

## Where these stand

Everything above is merged into `main` but **not yet in the sender's hands**.
The sender runs Linux 4.1.1. The Mac betas go first, one change at a time
(4.1.3 build 1849 is out for testing; 4.1.4 to 4.1.6 are prepared, see
`docs/release-4.2-drafts/mac-betas.md`); then one Windows and one Linux beta;
then the release planned as 4.2. A reply to the sender is drafted in
`docs/release-4.2-drafts/` and is not sent.

## For the owner

Nothing here is a clear bug. These need your judgement:

1. **Side panel width on Linux.** On Linux the panel's width comes from the
   tile size setting; it can't be dragged wider like the Windows panel. The
   sender asked to "scale it". A drag handle would be a design change, so it
   was not done.
2. **Sort by kind.** Left out of PR #58 as redundant with the default order.
   If the sender still wants it after trying 4.2, it could come back as its
   own sort.
3. **Autocorrect for text.** Proposed to skip (it would change circuit
   labels). If wanted at all, a spell-check underline in Notes only, with no
   auto-replace, would be the safe form.
4. **Replying to the sender.** The draft waits until the Linux beta or 4.2
   is out.
