# What's New text for 4.2 (draft)

All three apps say it themselves: **What's New in CedarLogic 4.2**, one screen shown once after
the update (and from Help > What's New in CedarLogic). Its words are in
`mac/CedarCore/include/CedarWhatsNew.h`, the same for each app. Its key is "4.2"; the 0.4 tour
it replaces keeps its "0.4" key, so nobody gets the update's full intro again.

## No message after updating

The one-time `whats-new-4-2` message once drafted here for `message.json` isn't needed: the
screen above shows on Windows and Linux too. Don't add it, or people would be told twice.
Drop the expired `whats-new-4-1-1` from `message.json` in CedarLogic-Releases (and
`docs/message.json`) when convenient, and check it: `message_check docs/message.json`.

## Website

`/whats-new/` lists the release by itself from the GitHub release's first eight points, under
`#v4.2`. The highlight tiles above it still describe 0.4; leave them.
