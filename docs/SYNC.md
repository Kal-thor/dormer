# Syncing Dormer between devices

Dormer keeps notebooks as plain files in one folder (see [FORMAT.md](FORMAT.md)), so any file-sync tool can share
them. Dormer itself has no server and no account.

## Recommended: Syncthing
Syncthing syncs folders directly between your devices (peer to peer, no cloud). It runs on Linux, Windows, macOS and
Android ([Syncthing-Fork](https://github.com/Catfriend1/syncthing-android) on Android).

1. Install Syncthing on each device and pair the devices.
2. Share the Dormer folder: `~/Documents/Dormer` on Linux by default, `Documents\Dormer` on Windows (Settings →
   Notebook folder shows the path).
3. **Android:** in Dormer, open Settings → **Keep Notebooks in Shared Storage**. Android asks you to allow "All files
   access" once. Dormer then copies your notebooks to `Documents/Dormer` in shared storage, where Syncthing can share
   them. The app-private folder Dormer uses by default is invisible to other apps.
4. Keep one device that's often on (a desktop or a NAS) if your phone and laptop are rarely online at the same time.

Optional: add `.history` to Syncthing's ignore patterns if you don't want page history on every device. Search
indexes live in the cache folder and never sync.

## Nextcloud, ownCloud, Dropbox, OneDrive
Point Dormer's notebook folder (Settings → Choose Another Folder…) at a folder the desktop client keeps in sync.
On Android, the Nextcloud app only uploads; for two-way sync use an app such as FolderSync with the shared-storage
folder from step 3 above.

## What happens when two devices edit at once
- An open page that changes on disk updates in place. If you were typing at the same moment, both edits are merged.
  Where you both changed the same box, the other device's version appears just below yours, and a copy of it goes into
  History.
- If the sync tool makes a conflict copy (two devices edited the same page while apart), Dormer picks it up, keeps it
  in the page's History, and shows a bar on the page: **Merge Both**, **Compare…** or **Keep Mine**. Ink and the
  section order merge on their own.
- Nothing is thrown away: the other device's copy always stays in History.
