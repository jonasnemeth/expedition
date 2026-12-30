// Keeps ads out of YouTube's player. They come from the same servers as the videos, so
// filter lists can't tell them apart. But YouTube tells its player which ads to show,
// in answers written as JSON: this takes that part out before the player sees it.
// If an ad starts all the same, it's skipped to its end.
//
// It runs in YouTube's pages before anything else does, and only while the content
// blocker is on there. When ads come back, YouTube has probably renamed something:
// the names to look for are in uBlock Origin's lists (uAssets, filters/quick-fixes.txt).
(() => {
  "use strict";

  const AD_PARTS = ["adPlacements", "adSlots", "playerAds", "adBreakHeartbeatParams"];
  const COMPLAINTS = ["enforcementMessageViewModel", "bkaEnforcementMessageViewModel"];
  const isObject = (v) => typeof v === "object" && v !== null;

  function cleanPlayer(answer) {
    if (!isObject(answer)) return;
    for (const part of AD_PARTS) if (part in answer) delete answer[part];
    const messages = answer.auxiliaryUi?.messageRenderers;
    if (isObject(messages)) for (const name of COMPLAINTS) delete messages[name];
  }

  // Shorts come as a list, with ads in between.
  function cleanShorts(answer) {
    if (!Array.isArray(answer?.entries)) return;
    answer.entries = answer.entries.filter(
      (e) => !e?.command?.reelWatchEndpoint?.adClientParams?.isAd,
    );
  }

  const isAdTile = (v) =>
    isObject(v) && ("adSlotRenderer" in v || v.richItemRenderer?.content?.adSlotRenderer !== undefined);

  // Tiles among the videos of a list. Taken out, they leave no hole.
  function cleanTiles(value, depth = 0) {
    if (!isObject(value) || depth > 40) return;
    if (Array.isArray(value)) {
      for (let i = value.length - 1; i >= 0; --i)
        if (isAdTile(value[i])) value.splice(i, 1);
        else cleanTiles(value[i], depth + 1);
      return;
    }
    for (const key in value) cleanTiles(value[key], depth + 1);
  }

  const LISTS = ["contents", "onResponseReceivedActions", "onResponseReceivedEndpoints", "onResponseReceivedCommands"];

  function clean(answer) {
    try {
      if (!isObject(answer)) return answer;
      for (const one of Array.isArray(answer) ? answer : [answer]) {
        if (!isObject(one)) continue;
        cleanPlayer(one);
        cleanPlayer(one.playerResponse);
        cleanPlayer(one.endpoint?.watchEndpoint?.unserializedPrefetchData?.playerResponse);
        cleanShorts(one);
        cleanShorts(one.reelWatchSequenceResponse);
        for (const list of LISTS) if (isObject(one[list])) cleanTiles(one[list]);
      }
    } catch {
      // Better an ad than a page that doesn't work.
    }
    return answer;
  }

  // To a page that asks, these look like the browser's own functions.
  const originals = new WeakMap();
  const wrap = (owner, name, apply) => {
    const wrapped = new Proxy(owner[name], { apply });
    originals.set(wrapped, owner[name]);
    owner[name] = wrapped;
  };
  wrap(Function.prototype, "toString", (f, self, args) => Reflect.apply(f, originals.get(self) ?? self, args));

  wrap(JSON, "parse", (f, self, args) => clean(Reflect.apply(f, self, args)));
  wrap(Response.prototype, "json", (f, self, args) => Reflect.apply(f, self, args).then(clean));

  const response = Object.getOwnPropertyDescriptor(XMLHttpRequest.prototype, "response");
  Object.defineProperty(XMLHttpRequest.prototype, "response", {
    ...response,
    get: new Proxy(response.get, {
      apply(f, self, args) {
        const value = Reflect.apply(f, self, args);
        return self.responseType === "json" ? clean(value) : value;
      },
    }),
  });

  // What the first page brings along in its own scripts.
  for (const name of ["ytInitialPlayerResponse", "ytInitialData", "ytInitialReelWatchSequenceResponse"]) {
    let value;
    Object.defineProperty(window, name, {
      configurable: true,
      enumerable: true,
      get: () => value,
      set: (v) => {
        value = clean(v);
      },
    });
  }

  // YouTube borrows untouched functions from an empty frame. It gets these instead.
  wrap(Node.prototype, "appendChild", (f, self, args) => {
    const node = Reflect.apply(f, self, args);
    try {
      if (node instanceof HTMLIFrameElement && node.contentWindow?.location.href === "about:blank") {
        const inside = node.contentWindow;
        inside.JSON.parse = JSON.parse;
        inside.fetch = window.fetch;
        inside.Request = window.Request;
        inside.Response.prototype.json = Response.prototype.json;
      }
    } catch {
      // Another site's frame is none of our business.
    }
    return node;
  });

  // The net below: an ad that plays is muted and put to its end.
  const SKIP = ".ytp-skip-ad-button, .ytp-ad-skip-button, .ytp-ad-skip-button-modern";
  let mutedHere = null;

  function passAd(event) {
    const video = event.target;
    if (!(video instanceof HTMLVideoElement)) return;
    const player = video.closest(".html5-video-player");
    if (!player) return;
    if (player.classList.contains("ad-showing")) {
      if (!video.muted) {
        video.muted = true;
        mutedHere = video;
      }
      if (Number.isFinite(video.duration) && video.currentTime < video.duration - 0.2)
        video.currentTime = video.duration - 0.1;
      player.querySelector(SKIP)?.click();
    } else if (mutedHere === video) {
      video.muted = false;
      mutedHere = null;
    }
  }
  for (const type of ["loadedmetadata", "playing", "timeupdate"]) document.addEventListener(type, passAd, true);
})();
