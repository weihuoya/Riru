# AGENTS.md

This file describes how the Riru repository is organized and how to work in it. It is written for coding agents that know nothing about the project; read it before changing code.

## Project overview

Riru is a Magisk module plus native framework that injects code into Android's zygote process so that "Riru modules" can run their code inside apps and `system_server`. It requires Android 9.0 (API 28)+ and a Magisk-rooted device.

The project is **deprecated**. The last upstream release is v26.1.7, and both `README.md` and `template/magisk_module/README.md` tell users and module authors to migrate to Zygisk. Treat the code as maintenance-only; do not add features or modernize dependencies unless explicitly asked.

Riru and Zygisk are incompatible. `post-fs-data.sh` refuses to start the daemon when `ZYGISK_ENABLE=1`.

Runtime code runs as root inside zygote and every process forked from it. A crash or bad hook can bootloop the device or break every app, so changes need to be small and conservative.

## Repository layout

- `riru/` — the core payload (`libriru.so`) and injection loader.
  - `src/main/cpp/entry.cpp` — exported `init()` entry point called by the loader.
  - `src/main/cpp/jni_hooks.{h,cpp}` — installs the `jniRegisterNativeMethods` hook and replaces Zygote's native fork/specialize functions with version-specific wrappers.
  - `src/main/cpp/module.{h,cpp}` — discovers, validates and stores loaded Riru modules.
  - `src/main/cpp/hide_utils.{h,cpp}`, `src/main/cpp/hide/hide.cpp` — hide Riru and module libraries from `/proc/<pid>/maps` and the linker's `soinfo` list.
  - `src/main/cpp/loader/loader.cpp` — builds `libriruloader.so`, the native-bridge library that bootstraps `libriru.so` in zygote.
  - `src/main/cpp/include_riru/riru.h` — the public, C-compatible module API (v26, minimum API 24).
  - `src/main/cpp/util/` — `dlopen` namespace helper, ELF symbol lookup, Android property reads, and the `rirud` socket client.
  - `src/main/cpp/CMakeLists.txt` — native build; produces `libriru.so`, `libriruhide.so`, `libriruloader.so`.
- `rirud/` — a Java Android app (`rirud.apk`) that is not installed normally. `post-fs-data.sh` prefers the native `rirud` executable built from `riru/src/main/cpp/rirud/main.cpp` (packaged under `bin/<abi>/rirud`) when SELinux is permissive or disabled. Enforcing systems use `riru.Daemon` through `app_process`, which retains file-context checks and repair. The daemon exposes a root-only UNIX socket that zygote uses to enumerate modules and read files it cannot access itself.
- `stub/` — `java-library` with compile-only `android.os` classes (`SELinux`, `ServiceManager`, `SystemProperties`, `IBinder`). `riru` and `rirud` use `compileOnly project(':stub')`, so these classes exist only to satisfy the compiler; the real framework classes are used at runtime. Add methods here when new hidden APIs are needed.
- `external/` — vendored third-party sources and a local Java library module that replace all former Maven `dev.rikka.*` runtime/library dependencies and Prefab packages. `external/CMakeLists.txt` builds the native static libraries (`cxx`, `xhook`, `proc-maps-parser`) with the aliases `cxx::cxx`, `xhook::xhook`, and `proc-maps-parser::proc-maps-parser`.
  - `external/xhook/` — xHook 1.2.0 from `RikkaW/xhook-prefab` commit `8326a44ebb90e992af88306d972e181400498dad` (iQIYI xHook, MIT/BSD license in `LICENSE`; Rikka's trimmed variant without exported default visibility and without `xh_jni.c`). Public header: `external/xhook/include/xhook.h`. Local fixes: zero-initialize the `sigaction` used for SIGSEGV protection, bound/validate `/proc/self/maps` parsing (`pathname_pos`), free compiled regexes on registration failure, retry handler registration after failure, and reject zero hash-table counts in ELF validation.
  - `external/cxx/` — `topjohnwu/libcxx` commit `b74fd5905f1064c1a33b213fca58b45441651ad1` (the `cxx-source` submodule pinned by `RikkaW/libcxx-prefab` tag `v1.2.0`; LLVM libc++ 11.0.0 `_LIBCPP_VERSION` 11000 plus `libc++abi` sources, dual MIT/University of Illinois license in `LICENSE.TXT`). Source lists mirror `external/cxx/Android.mk` and compile flags/defines follow its recipe plus explicit `-fno-exceptions -fno-rtti -fno-threadsafe-statics` for self-containment (compiled with the project's normal NDK API level so bionic math/signal availability and `_LIBCPP_HAS_*` macros match consumers, PIC static library, no exceptions/RTTI). Upstream `Android.mk` is kept only as a reference for flags; `CMakeLists.txt` in it is not used. Do not substitute default NDK STL or standard NDK prebuilt libc++ without checking `ANDROID_STL=none` and ABI/size behavior.
  - `external/proc-maps-parser/` — proc-maps-parser 1.0.0 from `RikkaW/proc-maps-parser-prefab` commit `d62313b5e21f6efe1606d426f2e9a5b7a4c55d42` (includes Riru's no-temporary-buffer patch and local hardening: bounded line parsing, `fgets` loop fix, list/iterator leak fixes, and format/type fixes; permissive MIT license in `LICENSE`). Its `include/pmparser.h` is exported via the target's `PUBLIC` include dir; the duplicate header formerly in `riru/src/main/cpp/include/` was removed.
  - `external/little-endian/` — `little-endian-data-stream` 1.0.2 Java sources (`rikka.io.LittleEndianDataInputStream` / `LittleEndianDataOutputStream`, package `rikka.io` unchanged) from `RikkaApps/RikkaX` commit `ae15cd4057ce232aac4a12681973fd89bdcbb6e5` (MIT license in `LICENSE`). Configured as local `java-library` project `:little-endian` via `settings.gradle` (`projectDir = external/little-endian`). The single `@NonNull` parameter annotation and `androidx.annotation` dependency were removed. Local fixes: `readLong()` used 32-bit `int` shifts by 24 for all bytes, so it was rewritten with proper 64-bit `long` shifts and `0xFFL` masks (this also fixes `readDouble()`); `writeBytes()` now follows the `DataOutput` contract (low byte per char, batched into a single `out.write(byte[], int, int)` call) instead of using default-charset `getBytes()`; fixed the `EOFException` message typo.
- `template/magisk_module/` — Magisk module template: `customize.sh`, `post-fs-data.sh`, `service.sh`, `module.prop`, `uninstall.sh`, `verify.sh`, `util_functions.sh`.
- `template/aar/` — templates for publishing the module API as a prefab AAR/POM.
- Root `build.gradle`, `settings.gradle`, `gradle.properties` — versions, Git-derived versioning, AAR publication. Build output goes to `out/`.
- `.github/workflows/main.yml` — CI build; `.github/workflows/issue.yml` — auto-closes EdXposed/Exposed issues.

## Toolchain and build

Required toolchain (pinned by the build and CI):

- Gradle 8.4 (wrapper with pinned `distributionSha256Sum`), Android Gradle Plugin 8.1.2, JDK 17 for running Gradle and `sdkmanager`. Java source/target compatibility remains 11.
- Android SDK platform 33, build-tools 34.0.0 (AGP 8.1.2 minimum is 33.0.1 and defaults to 34.0.0).
- NDK 26.0.10792818, CMake 3.22.1 (exact version pinned in `externalNativeBuild.cmake.version`, not `3.22.1+`).
- Native code is C++20 (`-std=c++20`). Gradle passes `ANDROID_STL=none`; the project links the vendored static `cxx` target built from `external/cxx` (still compiled with C++17 flags internally per upstream recipe) instead of the NDK STL.
- The project has **no external Maven library dependencies** and no AGP Prefab packages: `riru` and `rirud` depend only on `project(':little-endian')` and `compileOnly project(':stub')`. `settings.gradle` keeps `google()` and `mavenCentral()` for Android Gradle Plugin resolution only (the `s01.oss.sonatype.org` repository and `mavenLocal()` are not needed). Gradle, AGP 8.1.2, NDK 26.0 and SDK build-tools are still build toolchain downloads, not bundled libraries.
- Only `arm64-v8a` and `armeabi-v7a` are built (`abiFilters` in `riru/build.gradle`). The x86 branches in `loader/loader.cpp` and `customize.sh` are legacy and are not exercised by the current Gradle build.
- SDK location comes from `ANDROID_HOME`/`ANDROID_SDK_ROOT` or an untracked `local.properties`.
- AGP 8 conventions: `riru` and `rirud` declare `namespace` and `applicationId` explicitly (`riru.core` and `riru.rirud`) and omit `package` from `AndroidManifest.xml`. Archive tasks use `archiveFileName`/`destinationDirectory` (Gradle 8 removed `archiveName`/`destinationDir`). Native packaging resolves `.../<variant>/out/lib` directories under `intermediates/stripped_native_libs` and `obj` directories (containing `<abi>/rirud`) under `intermediates/cxx` or `intermediates/cmake` at execution time, rooting `from(...)` at those directories so files land at `lib/<abi>/*.so` and `bin/<abi>/rirud` without `eachFile` path rewriting (with `includeEmptyDirs = false`). `rirud` sets `buildFeatures.buildConfig = true` explicitly and keeps `riru.**` via ProGuard rules to stay safe under AGP 8's default R8 full mode.

Versioning is derived from Git, not from a property file:

- `riruApiVersion = 26`, `riruMinApiVersion = 24`, `versionNameMinor = 1`, `versionNamePatch = 7` are in root `build.gradle`.
- `versionName = v26.1.7.r<commit-count>.<10-char-hash>`, `versionCode = <commit-count>`.
- Both are computed from `refs/remotes/origin/master`, **not from HEAD**. Root `build.gradle` runs the `git` CLI (`git rev-parse --short=10` and `git rev-list --count`) through `ProcessBuilder` without JGit or other buildscript Maven dependencies. If the ref is missing or `git` fails, Gradle configuration throws an error; if it is stale, the version does not reflect your working tree. CI explicitly pins it to the `v26.1.7` base commit SHA `ab3086ec9fdadc5d6eab86998f557f87de204280` directly via `git update-ref` (no tag or remote branch fetch required, so repository tags can be removed without breaking version computation):

```bash
git fetch --no-tags origin master:refs/remotes/origin/master
```

Building also requires the `.git` directory. A source tarball without Git metadata cannot be built.

Common commands:

```bash
./gradlew zipRelease            # full build -> out/riru-<version>-release.zip
./gradlew zipDebug              # debug variant (verbose logs, unstripped native libs)
./gradlew -PRIRU_NO_HIDE=true zipRelease   # skip maps hiding and omit libriruhide.so
./gradlew -PRIRU_NO_HIDE=true -PRIRU_ALLOW_SELINUX_DISABLED=true zipRelease
                                           # lab/test builds only: let rirud accept UID 0 peers
                                           # when SELinux is disabled (Lepton container)
./gradlew :riru:assembleRelease # assemble; the variant is finalized by the zip task
./gradlew clean                 # deletes build dirs and out/

./gradlew :riru:pushRelease             # adb push the zip to /data/local/tmp
./gradlew :riru:flashRelease            # adb shell su -c magisk --install-module
./gradlew :riru:flashAndRebootRelease   # flash, then reboot
```

`push`/`flash`/`flashAndReboot` require a connected rooted device and `adb` on `PATH`. Debug variants have the same tasks (`pushDebug`, `flashDebug`, ...).

The Magisk zip is assembled from the template plus:

- `libriru.so` under module `lib/` or `lib64/`; `libriruhide.so` is included only when maps hiding is enabled.
- `libriruloader.so` under module `system/lib/` or `system/lib64/`.
- `rirud.apk` and the shell scripts.

Every packaged file inside the ZIP gets a sibling `.sha256sum`; `verify.sh` checks those hashes during installation. Keep the inner hashing step in mind when adding files. CI no longer generates an outer `SHA256SUMS` file.

### Publishing the module API

```bash
./gradlew generateLibrary -Psigning.password=<gpg-passphrase>
```

This copies `include_riru/riru.h` into the AAR prefab include dir, builds the AAR/POM/source/javadoc jars for `dev.rikka.ndk:riru:26.0.0` under `out/aar/dev/rikka/ndk/riru/26.0.0/`, and GPG-signs each artifact. It needs `gpg` and a configured key. `template/aar/riru.aar/prefab/modules/riru/include/` is generated and gitignored; do not edit it by hand.

## Runtime architecture

1. `template/magisk_module/system.prop` sets `ro.dalvik.vm.native.bridge=libriruloader.so`. Zygote loads that native-bridge library automatically.
2. `libriruloader.so`'s constructor (`loader/loader.cpp`) checks `uid == 0` and that the process name is `zygote`, `zygote32`, `zygote64`, `usap32` or `usap64`. It connects to the abstract UNIX socket `rirud`, obtains the Magisk tmpfs path and the original native-bridge value, then `dlopen`s `<magisk-path>/.magisk/modules/riru-core/lib(64)/libriru.so` and calls its exported `init(handle, magisk_path, rirud)`.
3. `init()` (`entry.cpp`) stores the Magisk path, prepares the maps-hiding library, installs JNI hooks, and loads modules.
4. `jni_hooks.cpp` hooks `jniRegisterNativeMethods` in `libandroid_runtime.so` with xhook. If that symbol is unavailable, it falls back to overriding `JNIEnv::RegisterNatives` through `JNIEnvExt::SetTableOverride` in `libart.so`. It replaces `com.android.internal.os.Zygote#nativeForkAndSpecialize`, `#nativeSpecializeAppProcess` and `#nativeForkSystemServer` with wrappers for many Android and Samsung signatures. Each wrapper calls module pre-callbacks, the original method, then post-callbacks.
5. After a successful fork/specialize, hooks are restored and `Entry::Unload()` unloads modules that allow it and self-unloads Riru when possible. Modules without app-facing callbacks are unloaded automatically; API 25+ modules control this through `allowUnload`.
6. `module.cpp` asks `rirud` for the module list, per 32/64-bit. A Riru module is any enabled Magisk module containing `riru/lib/` or `riru/lib64/`; the daemon returns `<Magisk module directory>@<library name>` IDs. Each library is `dlopen`ed, its exported `init(Riru *)` is called, and the returned `moduleApiVersion` must be in `[24, 26]`. Loaded modules are reported back to `rirud` for status display.
7. `rirud` (native `riru/src/main/cpp/rirud/main.cpp` on permissive/disabled SELinux systems, with the Java implementation in `rirud/src/main/java/riru/Daemon.java`, `DaemonSocketServerThread.java`, `DaemonUtils.java` used on enforcing systems and as a fallback) runs as root under the `u:r:zygote:s0` SELinux context. It only accepts peers with uid 0 and that context (the opt-in `RIRU_ALLOW_SELINUX_DISABLED` test switch also accepts uid 0 when SELinux is disabled). Its protocol is little-endian, length-prefixed actions: read file, read directory, write status, read original native bridge, read Magisk tmpfs path, and read modules. The private actions are allowed only on the first connection from a given PID. It monitors the `system_server` process, restarts the appropriate zygote if Riru failed to load, and writes human-readable status into `module.prop` (shown in Magisk). Status writes must truncate/write the existing `module.prop` inode directly in place (under the native `g_prop_mutex` or Java `synchronized`), never `rename` a temporary file over `module.prop`: `post-fs-data.sh` bind-mounts the shared `TMPPROP` inode onto both `$MIRRORPROP` and `$MODDIR/module.prop` inside the daemon's `unshare -m` mount namespace, so `rename` fails with `EBUSY` and any replacement inode would detach from the mirror bind mount.
8. Native `rirud` accepts two optional environment controls for manually staged deployments. `RIRU_LOADER_PATH` selects an absolute loader path and is used consistently for property checks and restoration after zygote death. `RIRU_NO_AUTO_RESTART=1` prevents the daemon from restarting zygote when injection is absent; the operator remains responsible for the single explicit restart. Both default to the standard upstream behavior, and the Java daemon does not implement these controls.
9. Hiding works at two levels. `libriruhide.so` (`hide/hide.cpp`) remaps the matching memory ranges to anonymous memory so they disappear from `/proc/<pid>/maps`; it is loaded only when needed and `dlclose`d afterwards. `hide_utils.cpp` removes Riru and module `soinfo` entries from the linker's `solist` so they disappear from `dl_iterate_phdr`.

Runtime state written by `rirud` lives under `/dev/riru(64)_<random>/` (`api`, `version`, `version_name`, `modules/<id>/{hide,api,version,version_name}`). The random suffix is stored in `/data/adb/riru/dev_random`.

## Module API

`riru/src/main/cpp/include_riru/riru.h` is the ABI between Riru and modules. It defines the `Riru` object passed to `init`, `RiruVersionedModuleInfo`, and the `RiruModuleInfo` callback table. API version and minimum version are in root `build.gradle`; the published AAR version is `<apiVersion>.0.0` (currently 26.0.0).

When changing this header, remember existing modules are compiled against the struct layout. Only append fields and bump `riruApiVersion`/`riruMinApiVersion` deliberately; do not reorder or remove existing fields.

Modules are built with `RIRU_MODULE` defined; that macro changes a couple of declarations (for example the `shouldSkipUid` slot and the `init` export). The published AAR is a prefab package: consumers use `find_package(riru)` and link against `riru`.

## Code conventions

- The repository's documentation, comments, identifiers and commit messages are in English.
- `.clang-tidy` is the source of truth for C++ naming: types and functions `CamelCase`, variables and parameters `lower_case`, class members `lower_case_` with a trailing underscore, namespaces `lower_case`, macros `UPPER_CASE`, constants `CamelCase` with a `k` prefix. Braces are required even for single-line `if` bodies (`ShortStatementLines: 1`).
- C++ uses 4-space indentation. Code is built without exceptions and RTTI (`-fno-exceptions -fno-rtti`). Release builds use `-Os`, hidden visibility and stripped binaries; keep new code small and avoid adding exported symbols.
- Logging uses `include/logging.h`: `LOGV`/`LOGD` are compiled out with `NDEBUG`, `LOGI`/`LOGW`/`LOGE` remain, and `PLOGE` appends `errno`. Tags are `Riru` on 32-bit and `Riru64` on 64-bit. Avoid noisy release logs, especially in hide-related paths.
- Java is Java 11 (`var` is used), 4-space indentation, package `riru`. `rirud` deliberately uses Android hidden APIs and reflection; add missing signatures to `stub/` rather than vendoring framework code. Keep ProGuard rules for `riru.Daemon` and `riru.Installer` `main` methods; release builds enable minification and resource shrinking.
- All text files are LF by `.gitattributes`; `.bat` files are CRLF. Shell scripts in the Magisk zip are normalized to LF during packaging.
- Do not manually edit generated content: `config.cpp` comes from `template/config.cpp`, version fields in `module.prop` are Gradle placeholders, and the AAR include directory is generated.

## Testing and verification

There is no automated test suite: no unit tests, instrumentation tests or lint gate (`lint.checkReleaseBuilds` is disabled). CI only performs a release build.

Verification therefore means:

1. `./gradlew zipRelease` (or at least `zipDebug`) must configure and build successfully.
2. For runtime changes, install the resulting zip on a rooted Android 9.0+ device with Magisk (preferably via the `flashRelease` task or Magisk app), reboot, and check:
   - logcat tags `Riru` / `Riru64` for load and hook messages;
   - the module description in Magisk, which `rirud` updates with loaded modules or a failure reason (native `rirud` status strings are English-only, and Java `strings.xml` status strings are also stripped of emoji prefixes: with `persist.sys.locale` or `ro.product.locale` set to `zh-CN`/`zh-TW`, rebuild via `./gradlew zipRelease` and confirm the native daemon's `module.prop` description still uses the English `status_*` strings and formats `%zu`/`%s` without placeholder corruption);
   - `/dev/riru*` state files and `rirud` socket behavior when relevant;
   - native `rirud` survives a client disconnect during a socket response (`SIGPIPE` must not terminate it), and enforcing systems select the Java daemon to preserve file-context repair.
3. Reboot behavior matters: zygote injection runs early in boot, so a bad change can prevent boot. Keep a recovery path handy.

There is no host-side way to exercise the zygote hooks; they require a real device.

### Vendored external dependency verification

Dependency self-containment check (must print nothing):

```sh
grep -rn -E "dev\.rikka\.(ndk|rikkax)|org\.eclipse\.jgit|prefab true|find_package\((xhook|cxx|proc-maps-parser)|androidx\.annotation" \
  build.gradle settings.gradle riru/build.gradle rirud/build.gradle \
  riru/src/main/cpp/CMakeLists.txt external/little-endian
```

CI build checks (run twice so both `riruhide` and the Lepton native daemon path are exercised):

```sh
gh workflow run main.yml -R <owner>/Riru -f no_hide=false -f allow_selinux_disabled=false
gh run watch <run-id-1> -R <owner>/Riru
gh workflow run main.yml -R <owner>/Riru -f no_hide=true -f allow_selinux_disabled=true
gh run watch <run-id-2> -R <owner>/Riru
gh run download <run-id-1> -R <owner>/Riru -n riru-release -D <dir-default>
gh run download <run-id-2> -R <owner>/Riru -n riru-release -D <dir-lepton>
gh release download latest -R <owner>/Riru -D <rel-dir> --clobber
gh release view latest -R <owner>/Riru --json tagName,assets
```

Expected and pass criteria:

- Both CI runs succeed; every per-file `.sha256sum` inside each ZIP matches its sibling file (verify with a hash check loop after unzipping), and `unzip -t` reports no errors.
- `gh release view latest` reports tag `latest` with **exactly one asset** (the release `.zip` from the standard `no_hide=false`, `allow_selinux_disabled=false` build and **no** `SHA256SUMS` asset); `git ls-remote --tags origin` lists no version tags other than `latest`. Downloading that release zip via `gh release download` succeeds and its inner `.sha256sum` files all match. Lab (`allow_selinux_disabled=true`) runs do not alter or overwrite release `latest` assets.
- `./gradlew --version` reports `Gradle 8.4` with Launcher JVM 17. In the build log, CMake resolves to the SDK-installed `3.22.1` (not a newer runner-preinstalled CMake).
- ZIPs contain `lib/arm64-v8a/libriru.so`, `lib/armeabi-v7a/libriru.so`, `lib/arm64-v8a/libriruloader.so`, `bin/arm64-v8a/rirud`, `bin/armeabi-v7a/rirud`, `rirud.apk`, and `module.prop` (also check both ABIs have `libriru.so` and `libriruloader.so` under `lib/<abi>/` and non-empty native `bin/<abi>/rirud`); `unzip -p rirud.apk classes.dex | strings` (or DEX string check) contains `riru/Daemon` and `riru/Installer` (R8 output not stripped); `lib/arm64-v8a/libriruhide.so` is present only when `no_hide=false`. Link `libc++`/`liblog` with `readelf -d` (or `llvm-readelf -d`): native executables/libraries must not require `libc++_shared.so` from Maven Prefab (they statically link the vendored `cxx`).
- Host-side `LittleEndian` unit check (JDK 17): compile the two Java files in `external/little-endian/src/main/java/rikka/io/` together with a small `main` test that round-trips `writeLong`/`readLong` for `0L`, `0x0102030405060708L`, `-1L`, `Long.MIN_VALUE`, `Long.MAX_VALUE`, `0x80000000FFFFFFFFL`, round-trips `writeDouble`/`readDouble` for `0.0`, `-0.0`, `1.25`, `-123.456`, `Double.MAX_VALUE`, `Double.MIN_VALUE` (compare with `Double.doubleToRawLongBits`), checks little-endian byte order of `writeInt`, and verifies `close()` closes the wrapped `InputStream`. Pass criteria: process exits 0 with no `AssertionError`. Upstream 1.0.2 fails the `readLong` assertions; the vendored fixed source passes. Also test `writeBytes("A\u00e9")` and verify the captured stream bytes are exactly `[0x41, 0xe9]` and `s.length()` bytes were written.
- Bind-mounted `module.prop` status write check (regression test for `EBUSY` on real Magisk): before starting `rirud` in Lepton or a test shell, copy `module.prop` to a separate `$TMPPROP`, `mount --bind "$TMPPROP" <RIRU_CORE>/module.prop` (and a second bind mount to a mirror path like `post-fs-data.sh`), start native `rirud` inside `unshare -m` so the daemon's mount namespace retains the bind mount, then `umount` only in the outer namespace. Pass criteria: `/proc/<rirud_pid>/mountinfo` still lists `module.prop` as a mountpoint; after module load `module.prop` `description=` changes from the initial placeholder to ASCII `description=[ Riru is working normally. Loaded 1 modules, lspd. ] ...`, the same updated description is visible through `$TMPPROP` and the mirror path, and logcat contains neither `fail to write status` nor `failed to replace module.prop`.
- On a rooted device or a Lepton test container (`no_hide=true`, `allow_selinux_disabled=true`): `ro.dalvik.vm.native.bridge` resets to `0`; logcat `Riru64` (and 32-bit `Riru` where present) shows `module loaded: ...` and `replaced com.android.internal.os.Zygote#...` (proving vendored `xhook` PLT hooks work); zygote's `libriru` reads modules over the `rirud` socket (proves native socket and proc/maps handling work). `module.prop` `description=` contains plain ASCII English text (`Riru is working normally. Loaded <n> modules...`) with substituted numbers and no format-specifier literals or non-ASCII characters (proves native `rirud` status formatting); the Java daemon fallback path likewise writes a `description=` without any emoji characters.

## CI and release

`.github/workflows/main.yml` runs only through manual dispatch (permissions `contents: write`). It:

- checks out with full history and pins `refs/remotes/origin/master` directly to commit SHA `ab3086ec9fdadc5d6eab86998f557f87de204280` (the `v26.1.7` base commit; independent of remote tags);
- installs JDK 17 and uses it for both `sdkmanager` and Gradle;
- installs platform 33, build-tools 34.0.0, NDK 26.0.10792818 and CMake 3.22.1;
- optionally configures APK signing from `KEY_STORE`, `KEY_STORE_PASSWORD`, `ALIAS`, `KEY_PASSWORD` secrets, writing `androidStoreFile`/`androidStorePassword`/`androidKeyAlias`/`androidKeyPassword` into `gradle.properties`;
- runs `./gradlew --no-daemon --no-build-cache zipRelease`;
- uploads `dist/` (the release zip only, no outer `SHA256SUMS`) as the `riru-release` Actions artifact for every run.
- for standard builds (`allow_selinux_disabled=false`), also publishes only `dist/*.zip` (no outer `SHA256SUMS` asset) to the GitHub Release with tag `latest` (`Latest`) via `softprops/action-gh-release@v2` with `overwrite_files: true` and `make_latest: true`. The inner `.sha256sum` files inside the ZIP stay because Magisk's `verify.sh` installer flow requires them. Lab builds with `allow_selinux_disabled=true` intentionally skip release publishing so they never overwrite the standard `latest` release.

The workflow publishes only the `latest` GitHub Release and does not publish the AAR. Repository version tags and old releases are not needed by CI. `.github/workflows/issue.yml` auto-closes issues mentioning EdXposed or Exposed; it is unrelated to the build.

## Security and compatibility considerations

- Riru executes as root in zygote and in every forked process. Do not add network access, unnecessary allocations, exceptions or long-running work to injection paths.
- Do not weaken `rirud` authorization: it requires peer uid 0 **and** SELinux context `u:r:zygote:s0`, and restricts private actions to the first connection per PID. The socket is an abstract UNIX socket named `rirud`. The opt-in `RIRU_ALLOW_SELINUX_DISABLED` test build switch (default off) only accepts UID 0 peers with a null context when SELinux is disabled; it must not be enabled for device/production builds. When SELinux is disabled, `DaemonUtils.isLoaded()` falls back to checking zygote process names in `/proc/<pid>/comm`.
- Hiding is intentional, not an accident. Do not add paths, logs or files that make Riru or module libraries easy to detect, and do not remove the `HideFromMaps`/`HideFromSoList` calls. The `RIRU_NO_HIDE` build switch exists only for explicit no-hide builds: it skips `PrepareMapsHideLibrary()` and all `HideFromMaps()` calls, keeps the cheap `HideFromSoList()`, and omits `libriruhide.so` from the ZIP; default builds are unchanged.
- The native-bridge property must stay `libriruloader.so` while Riru is active. `Daemon` restores the original value after load and on zygote death. Other modules that modify `ro.dalvik.vm.native.bridge` break Riru; the installer surfaces this as a status error.
- On ROMs with incorrect SELinux rules, module files may be relabeled; `DaemonUtils` checks and resets contexts to `u:object_r:system_file:s0`. Errors are reported rather than hidden.
- Never commit keystores, signing passwords or `gradle.properties` secrets. CI expects the signing secrets above, and `generateLibrary` expects `-Psigning.password`.
- Licensing is mixed: `template/aar/riru.pom` declares the module API as MIT, while `util/elf_util.{h,cpp}` carry GPLv3 headers derived from LSPosed. Preserve those headers.

## Known gotchas

- `./gradlew` fails at configuration if `refs/remotes/origin/master` is absent; fetch it first. Builds from a Git-less source archive also fail.
- `versionName`/`versionCode` describe `origin/master`, not the checked-out commit. Update the ref if you need a version that reflects local work.
- Gradle builds only ARM ABIs, while the installer and loader still contain x86 legacy branches; do not assume x86 artifacts exist.
- `out/` is gitignored and deleted by the root `clean` task. Do not hand-edit files there.
- `settings.gradle` is listed in `.gitignore` but is tracked; be careful when relying on `git check-ignore` for build setup.
