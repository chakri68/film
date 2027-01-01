# Without internet

2 January 2027.

After one visit, https://film.chakri.me opens and works without internet. The browser stores the app, about 1.5 MB, and a line at the bottom of the page says when it has. Photos are never stored.

- **Each version is stored whole.** Every file is checked against the SHA-256 it was built with, and one that does not match stops the update. The version in use then stays until a later visit.
- **Updates.** The page opens with the stored version and looks for a newer one. If there is one and no photo or saved work has been opened yet, it switches at once. Otherwise it waits for the next visit, so work is never interrupted.
- The engine's files carry a mark of their contents in their address, and the version before is kept, so pages that are still open never mix versions.

Limits: a browser may clear stored pages it has not used for a while, and some private windows store nothing. The app then needs internet once more.

`web/offline/sw.js` does the work and `web/vite.config.ts` fills in its list of files.
