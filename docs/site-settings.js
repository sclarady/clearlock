// ClearLock website settings. This is the only file you need to edit
// when you release a new version.
//
// On GitHub Pages (yourname.github.io/yourproject) the page works out your
// GitHub name and project by itself, so those two can stay empty.
// Fill them in only if you use your own web address.

window.SITE = {
  githubUser: "",                          // example: "your-github-name"
  githubRepo: "",                          // example: "clearlock"

  version: "1.8",
  packageFile: "clearlock_1.8-1_all.deb",  // must match the file on your GitHub release

  // Windows version. It has its own GitHub release, NOT marked as the latest,
  // so that the Linux download keeps working.
  windowsVersion: "1.7",
  windowsTag: "windows-1.7",               // the tag of that release
  windowsFile: "ClearLock-Setup-1.7.exe",  // must match the file on that release

  contactEmail: "",                        // leave empty to hide it
  donateLink: "https://ko-fi.com/sclarady"  // leave empty to hide it
};
