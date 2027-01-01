import { call } from "./engine";

// Once visited, the app opens without internet. A newer version takes over when the page opens, and never while
// someone is working: then it waits for the next visit.
let working = false;
export const startedWork = () => void (working = true);

export async function keepOffline(onReady: () => void) {
  if (!import.meta.env.PROD || !("serviceWorker" in navigator)) return;
  const { serviceWorker } = navigator;
  let switching = false;
  const offer = (worker: ServiceWorker | null) => {
    if (!worker || !serviceWorker.controller || working) return;
    switching = true;
    worker.postMessage("switch");
  };
  serviceWorker.addEventListener("controllerchange", () => switching && !working && location.reload());
  try {
    // Chrome may never finish switching while this page still loads its files, so let the engine start first.
    await Promise.race([call({ type: "start" }), new Promise((resolve) => setTimeout(resolve, 10_000))]);
    const registration = await serviceWorker.register("/sw.js");
    offer(registration.waiting);
    registration.addEventListener("updatefound", () => {
      const worker = registration.installing;
      worker?.addEventListener("statechange", () => worker.state === "installed" && offer(worker));
    });
    await serviceWorker.ready;
    onReady();
  } catch {
    // Private windows and full disks may refuse. The app then works as before, with internet.
  }
}
