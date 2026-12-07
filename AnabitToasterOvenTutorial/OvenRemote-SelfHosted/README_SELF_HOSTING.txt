ANABIT OVEN REMOTE -- SELF-HOSTING AND ANDROID INSTALLATION
Start here. This folder contains the ready-to-host website and these instructions.

WHAT YOU ARE INSTALLING
This is a Progressive Web App (PWA), not an Android APK. It communicates
from Chrome on Android directly to your oven's ESP32 over Bluetooth.
No ChatGPT account, API key, database, Node.js installation or application
server is required. You need an HTTPS static website to distribute/load it.
Your desktop does not need to stay running after publishing.
You own your hosting account and decide when to update your copy.
This package does not depend on the tutorial author's hosted website.

FILES
  index.html             Website entry page
  app.mjs                App interface and Bluetooth connection logic
  protocol.mjs           BLE command/status handling
  style.css              App appearance
  manifest.webmanifest   Home-screen installation metadata
  sw.js                  Service worker and offline cache
  assets/                Logo, icons, fonts and font-license notices
  .nojekyll              Disables Jekyll processing on GitHub Pages
  README_SELF_HOSTING.txt These instructions
Keep the files together with their existing names and folder structure.
Do not upload the original Sites source checkout or its .git/.openai folders.
Those folders and the original hosting project identity are not included here.

OPTION A -- GITHUB PAGES
GitHub Pages supports HTTPS static hosting. Public repositories are supported
on GitHub Free. The repository and published website will be public; do not
add Wi-Fi passwords, private files or credentials to the repository.

1. Extract the ZIP on your computer.
2. Sign in to your own GitHub account (create an account if needed).
3. Create a new PUBLIC repository, for example: anabit-oven-remote.
   Initialize it with a README so the main branch exists.
4. In that repository, select Add file > Upload files.
5. Upload the CONTENTS of this folder, including assets/ and its contents.
   Do not upload the ZIP itself or nest the files inside another folder.
   index.html must be at the repository root, next to app.mjs and assets/.
6. Commit the uploaded files to main.
7. Ensure an empty file named .nojekyll is at the repository root. It is
   included in this package, but some file pickers hide dotfiles. If it was
   missed, use Add file > Create new file, name it .nojekyll, and commit it.
8. Open repository Settings > Pages.
9. Under Build and deployment, set Source to Deploy from a branch.
10. Choose branch main and folder /(root), then Save.
11. Wait for deployment. The Pages settings show the published site link;
    check the repository Actions tab if deployment fails.
    A project site normally has this form (replace both placeholders):
    https://YOUR-USERNAME.github.io/YOUR-REPOSITORY/
12. Enable Enforce HTTPS if that setting is offered and not already enabled.
13. Open YOUR published HTTPS link in Chrome on your Android phone.
    A GitHub repository/code page is not the app: use the Pages website URL.

OPTION B -- YOUR OWN HTTPS STATIC HOST
Upload this folder's website files to an HTTPS static host you control.
The document directory must contain index.html and the relative assets/ folder.
No build command is required. Select that directory as the published output.
Serve .mjs and .js as JavaScript (text/javascript or application/javascript),
.css as text/css, and .webmanifest as application/manifest+json.
Use a valid HTTPS certificate. If setting Permissions-Policy, allow
bluetooth=(self). Avoid embedding the app in another site's iframe.
A custom domain is optional. Do not disable browser security protections.

INSTALL ON YOUR ANDROID PHONE
1. Open YOUR hosted HTTPS URL in Chrome on Android while online.
2. Verify that the app loads and shows Toast, Bake and Broil.
3. Use the app's Install button (+) when offered, or Chrome's menu >
   Add to Home screen > Install (wording may vary).
4. Open Anabit Oven from the home-screen icon.
5. Close any BLE UART terminal connected to the oven.
6. Tap Connect, choose AnabitOven, and allow Bluetooth access when prompted.
7. Check the current mode and temperature before starting a run.
Installing adds a home-screen app; it does not install ESP32 firmware.
Bluetooth pairing here does not require a ChatGPT login.
The current app targets Chrome on Android; iPhone Safari is not supported.

FIRMWARE AND RUN BEHAVIOR
Upload the matching AnabitToasterOven firmware separately using Arduino IDE.
Newer controls are enabled based on capabilities reported by the firmware.
With the updated continue-on-disconnect firmware, an active run continues
locally if you close/background/disconnect the app. Reconnect to read current
temperature and remaining time. To stop remotely, use Stop oven and wait for
confirmation. Older firmware may stop heating when Bluetooth disconnects.
The app cannot confirm oven state while disconnected. Keep the oven's manual
power control accessible. The app is not an independent thermal cutoff.

UPDATES AND MAINTENANCE
Keep a backup of the version you have tested with your oven firmware.
To update, replace the website files in your repository/hosting directory,
including assets, manifest and service worker from the same release.
Publish the update, then reopen/refresh the phone app while online.
Normally no uninstall/reinstall is needed. Your own copy does not receive
updates automatically from the tutorial author's website. Review and apply
new source releases yourself; keep hosting and account access active.
If editing files yourself, update the service-worker cache name and versioned
asset URLs together so installed apps do not retain an old cached release.
Cached files may allow offline opening after an initial online visit, but
browser storage can be cleared/evicted. Keep the HTTPS site available for
new installs, recovery and updates; do not rely on a cache as permanent hosting.

TROUBLESHOOTING
- Downloading/extracting this ZIP or opening index.html directly on the phone
  is not the supported installation method. Publish it over HTTPS first.
- A plain HTTP address on your computer's LAN is not a secure phone origin.
  localhost on your phone refers to the phone, not your desktop.
- If the site is 404, check deployment and index.html's location at /(root).
- If styles/icons are missing, check that assets/ and relative paths survived.
- If modules fail to load, check JavaScript MIME types and HTTPS.
- If Connect is unavailable, open the website directly in Chrome on Android,
  not a social app's built-in browser; verify Bluetooth permissions and HTTPS.
- If already connected elsewhere, disconnect the BLE UART terminal first.
- If the app is stale, reopen the hosted URL online and refresh. Clearing
  site data is a last resort: it removes saved settings and may require
  granting Bluetooth access again.

OFFICIAL REFERENCES
GitHub Pages creation and upload location:
https://docs.github.com/en/pages/getting-started-with-github-pages/creating-a-github-pages-site
GitHub Pages publishing source:
https://docs.github.com/en/pages/getting-started-with-github-pages/configuring-a-publishing-source-for-your-github-pages-site
GitHub Pages HTTPS:
https://docs.github.com/en/pages/getting-started-with-github-pages/securing-your-github-pages-site-with-https
Chrome Web Bluetooth:
https://developer.chrome.com/docs/capabilities/bluetooth
PWA installation:
https://web.dev/articles/install-criteria

Font-license notices are retained in assets/Inter-OFL.txt and Syne-OFL.txt.
