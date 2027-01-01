// Keeps complete copies of the app, so it opens without internet. Photos never come here.
// The build fills in the files of this version: [address, SHA-256] each.
const FILES = [];
const VERSION = "";
const NAME = `darkroom-${VERSION}`;
const ANY = { ignoreVary: true }; // the files are known by their contents, whatever a server says they depend on

async function fetched([url, expected]) {
  const response = await fetch(url, { cache: "reload" });
  const digest = new Uint8Array(await crypto.subtle.digest("SHA-256", await response.clone().arrayBuffer()));
  // Just after a new version is published, some servers still hand out the old one. Then the next visit tries again.
  if (!response.ok || Array.from(digest, (b) => b.toString(16).padStart(2, "0")).join("") !== expected) throw new Error(`${url} is from another version.`);
  return [url, response];
}
self.addEventListener("install", (event) => {
  event.waitUntil((async () => {
    const all = await Promise.all(FILES.map(fetched)); // all of them or none
    const cache = await caches.open(NAME);
    await Promise.all(all.map(([url, response]) => cache.put(url, response)));
  })());
});
self.addEventListener("activate", (event) => {
  event.waitUntil((async () => {
    // The version before stays, for pages that are still open with it.
    const old = (await caches.keys()).filter((name) => name.startsWith("darkroom-") && name !== NAME);
    await Promise.all(old.slice(0, -1).map((name) => caches.delete(name)));
    await self.clients.claim();
  })());
});
self.addEventListener("message", (event) => {
  if (event.data === "switch") event.waitUntil(self.skipWaiting());
});
self.addEventListener("fetch", (event) => {
  const { request } = event;
  if (request.method !== "GET" || new URL(request.url).origin !== self.location.origin) return;
  event.respondWith((async () => {
    const own = await caches.open(NAME);
    if (request.mode === "navigate" && /^\/(index\.html)?$/.test(new URL(request.url).pathname)) return (await own.match("/", ANY)) ?? fetch(request);
    return (await own.match(request, ANY)) ?? (await caches.match(request, ANY)) ?? fetch(request);
  })());
});
