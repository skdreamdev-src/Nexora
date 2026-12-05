# Download Nexora for Windows in parts

`Nexora.exe` is about 1 GB, more than GitHub allows for one file in a repository (100 MB). So
here it is packed in `Nexora.zip` and cut into **11 parts**, `Nexora.zip.001` to
`Nexora.zip.011`. Joined, they give exactly the `Nexora.exe` of the
[latest release](https://github.com/skdreamdev-src/Nexora/releases/latest) (version
`standalone-2026-12-05`), where you can also download it in one piece.

## Get it

1. Make an empty folder and download into it all 11 parts and `Join-Nexora.cmd`. To download a
   file: click its name in the list above, then the download button (arrow pointing down,
   "Download raw file") at the top right of the file.
2. Double-click **`Join-Nexora.cmd`**. It joins the parts, checks that nothing was damaged on
   the way, and unpacks `Nexora.exe` into the same folder. It needs about 3 GB of free disk
   space while it works. If Windows says "Windows protected your PC": **More info**, then
   **Run anyway**.

   With [7-Zip](https://www.7-zip.org/) instead: right-click `Nexora.zip.001`, then
   **7-Zip > Extract Here**.
3. Double-click `Nexora.exe`. Starting, the camera and the controls are explained in the
   [user guide](../Documentation/User_Guide.md).

## Check the parts

`SHA256SUMS.txt` lists the fingerprint (SHA-256) of every part, of the joined `Nexora.zip` and of
`Nexora.exe`. `Join-Nexora.cmd` checks the joined zip by itself. To check one part by hand, open
Command Prompt in the folder and type, for example:

```
certutil -hashfile Nexora.zip.003 SHA256
```

The zip also holds `Nexora-README.txt` and `THIRD_PARTY_NOTICES.txt` (the licences of every
bundled component).
