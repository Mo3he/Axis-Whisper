# Changelog

All notable changes to this project are documented here. Each version
links to its full release notes on GitHub.

The format is based on [Keep a Changelog](https://keepachangelog.com/).

## 1.9.6-3 - 2026-12-22

- Changes to the app; still upstream 1.9.6.
- **Security:** another website, open in the same browser, could change the app's
  settings while you were logged in to the camera as an administrator. A change now
  needs a POST request with the header `X-Whisper-Action`, which other websites
  can't send. Passwords are no longer part of an address either.
  The camera's own API can still be misused this way, which Axis
  [can't change](https://www.axis.com/files/faq/Advisory_Cross-Site_Request_Forgery.pdf):
  don't open other websites while you are logged in as an administrator.
- **Scripts** that changed settings through `config/settings?action=update` must
  change: send the settings as a form in a POST request to `config/settings`, with
  the header `X-Whisper-Action: save`
  ([example](https://github.com/Mo3he/Axis-Whisper#settings-from-a-script)).
  Reading the settings and `param.cgi` work as before.
- New look for the app's page, like Event Engine and the camera's own pages: a
  menu on the left, light and dark, and a layout for phones. It opens on the
  new **Transcripts** page, which shows what the app hears. All settings are the
  same, under Settings.
- Passwords saved on the app's page (MQTT and remote audio) are now kept in the
  camera's protected storage. Before, they were in plain text in the app's own
  settings file. The app moves saved passwords by itself at its first start.
- New **Names and terms** setting (`InitialPrompt`): a list of names and site
  words that helps whisper spell them your way. It is empty by default, which
  works as before.
- A short sentence is no longer said again and again in one transcript as often: the
  app gave whisper too little room after the speech. A transcript can take a little
  longer, because whisper looks at about 3 seconds more.
- A setting changed through the camera's own API (`param.cgi`) in the moment the
  app starts is now used about 5 seconds later. Before, the app could miss it
  and work with the old value until its next restart.
- The page tells when there is a newer version, with a link to it, and has a
  *Check for updates* button. The browser asks GitHub at most once a day.
- The menu can be reduced to its icons, with the button at the left of the header.
- Asked to stop while it was still starting, as right after an update, the app
  could miss that and stop only after up to 90 seconds. It now stops at once.
- After an update, the browser fetches the page's new style and script files by itself.
  Before, it could go on using the old ones, and the page looked wrong until a forced refresh.

## 1.9.6-2 - 2026-12-05

- Changes to the app; still upstream 1.9.6.
- A sentence whisper repeats in a loop ("Good morning. Good morning. Good
  mor...") is now shown once instead of being dropped. Before, the whole
  transcript was discarded as a hallucination, so speech that was heard
  correctly never reached the subtitles, the API or MQTT. A loop of single
  words is still dropped.

## 1.9.6-1 - 2026-11-30

- Changes to the app; still upstream 1.9.6.
- Settings can no longer hold a line break, whoever set it (settings page,
  API or `param.cgi`): the app removes it within 30 s. AXIS OS cannot read a
  line break back from a setting, so the next install or upgrade failed,
  AXIS OS removed the app, and installing it again could fail the same way.

## 1.9.6 - 2026-11-24

- Update to upstream 1.9.6.

## 1.9.5 - 2026-10-07

- Update to upstream 1.9.5.

## 1.9.4 - 2026-09-11

- Update to upstream 1.9.4.

## 1.9.3 - 2026-08-21

- Update to upstream 1.9.3.

## [0.2.11-Signed] - 2026-07-21 - Whisper Subtitles 0.2.11 (Signed)

- Packages are now signed with the Axis ACAP signing service and install
  normally on AXIS OS 12.10 and later.
- Vendor updated to `moshe@mohome.net` with the registered vendor ID.
- Upgrading from an earlier unsigned version can fail with "Couldn't
  install: app" (device log: "Vendor ID in manifest does not match the
  vendor ID of the previous version"). Back up your config, uninstall the
  old version, then install this one.

## [0.2.11] - 2026-07-08 - Whisper Subtitles 0.2.11

## [0.2.10] - 2026-07-07 - Whisper Subtitles 0.2.10

## [0.2.9] - 2026-07-07 - Whisper Subtitles 0.2.9

## [0.2.8] - 2026-07-07 - Whisper Subtitles 0.2.8

## [0.2.7] - 2026-07-07 - Whisper Subtitles 0.2.7

## [0.2.5] - 2026-07-07 - Whisper Subtitles 0.2.5

## [0.2.4] - 2026-07-06 - Whisper Subtitles 0.2.4

## [0.2.3] - 2026-07-05 - Whisper Subtitles 0.2.3

## [0.1.14] - 2026-07-04 - Whisper Subtitles 0.1.14

## [0.1.11] - 2026-07-03 - Whisper Subtitles 0.1.11

[0.2.11]: https://github.com/Mo3he/Axis-Whisper/releases/tag/v0.2.11
[0.2.10]: https://github.com/Mo3he/Axis-Whisper/releases/tag/v0.2.10
[0.2.9]: https://github.com/Mo3he/Axis-Whisper/releases/tag/v0.2.9
[0.2.8]: https://github.com/Mo3he/Axis-Whisper/releases/tag/v0.2.8
[0.2.7]: https://github.com/Mo3he/Axis-Whisper/releases/tag/v0.2.7
[0.2.5]: https://github.com/Mo3he/Axis-Whisper/releases/tag/v0.2.5
[0.2.4]: https://github.com/Mo3he/Axis-Whisper/releases/tag/v0.2.4
[0.2.3]: https://github.com/Mo3he/Axis-Whisper/releases/tag/v0.2.3
[0.1.14]: https://github.com/Mo3he/Axis-Whisper/releases/tag/v0.1.14
[0.1.11]: https://github.com/Mo3he/Axis-Whisper/releases/tag/v0.1.11
