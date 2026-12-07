const CACHE = 'anabit-oven-v5';
const FILES = ['./index.html?v=5','./style.css?v=5','./app.mjs?v=5','./protocol.mjs?v=5','./manifest.webmanifest','./assets/anabit-logo.png','./assets/icon-192.png','./assets/icon-512.png','./assets/Inter-Regular.ttf','./assets/Inter-SemiBold.ttf','./assets/Syne-SemiBold.ttf','./assets/Syne-Regular.ttf'];
self.addEventListener('install',event=>event.waitUntil(caches.open(CACHE).then(cache=>cache.addAll(FILES)).then(()=>self.skipWaiting())));
self.addEventListener('activate',event=>event.waitUntil(caches.keys().then(keys=>Promise.all(keys.filter(key=>key.startsWith('anabit-oven-')&&key!==CACHE).map(key=>caches.delete(key)))).then(()=>self.clients.claim())));
self.addEventListener('fetch',event=>{
  if(event.request.method!=='GET'||new URL(event.request.url).origin!==self.location.origin)return;
  if(event.request.mode==='navigate')event.respondWith(fetch(event.request).catch(()=>caches.match('./index.html?v=5')));
  else event.respondWith(caches.match(event.request).then(hit=>hit||fetch(event.request)));
});
