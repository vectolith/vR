# iOS app

The SwiftUI app is an iOS library/dashboard shell. It imports user-selected documents, stores security-scoped bookmarks in the app's Application Support directory, and offers 60 Hz and 120 Hz display-rate requests. Actual frame rate is device- and workload-dependent.

The app does not include an emulator core or launch imported games.

## Build

Requires Xcode 14 or newer. Open `vR.xcodeproj`, select the `vR` scheme, and build for an iOS Simulator or device. From the repository root:

```bash
xcodebuild -project ios/vR.xcodeproj -scheme vR -destination 'generic/platform=iOS Simulator' build
```
