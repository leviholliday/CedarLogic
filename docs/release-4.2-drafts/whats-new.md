# What's New text for 4.2 (draft)

The apps' What's New **tour** stays at its "0.4" key, so nothing replays; nothing to write there.

## Message for Windows and Linux after updating

4.1.1 on Windows and Linux can't say what an update does (that arrived after it), so this
one-time message does, as `whats-new-4-1-1` did. Add it **first** in `message.json` in
CedarLogic-Releases (and `docs/message.json`), drop the expired `whats-new-4-1-1`, set `from`
to release day and `until` about six weeks later, then check it:
`message_check docs/message.json` (mac/Tools/message_check.cpp).

```json
{
  "id": "whats-new-4-2",
  "from": "YYYY-MM-DD",
  "until": "YYYY-MM-DD",
  "platforms": ["linux", "windows"],
  "eyebrow": "CedarLogic 4.2",
  "title": "What's new in this update",
  "text": "Pick your own wire colours, give gates and labels colours, and try NAND only or NOR only in View > Side Panel, with new exercises in File > New from Template. The side panel can be sorted, moved to the right or (on Linux) dragged wider, and Help > Search Commands (Ctrl+Shift+P) finds any menu command.",
  "note": "The full notes are on the website.",
  "button": "Read the Notes",
  "later": 3,
  "url": "https://cedarlogic.netlify.app/whats-new/"
}
```

## Website

`/whats-new/` lists the release by itself from the GitHub release's first eight points, under
`#v4.2`. The highlight tiles above it still describe 0.4; leave them.
