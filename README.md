# HydrogenDeco

A Geode 6.1.0 C++ mod for the Geometry Dash 2.2091 level editor. It requests decoration from a user-configured OpenAI-compatible model. There are no built-in decoration patterns, palettes, trigger sequences, or offline generation paths.

| Platform | Architecture | Actions artifact |
| --- | --- | --- |
| Android (primary) | arm64-v8a, API 23+ | HydrogenDeco-Android64 |
| Windows | x86-64 | HydrogenDeco-Win64 |

## Install

Open [Builds](https://github.com/zer0pointgamer300-art/GDHydrogenDeco/actions/workflows/build.yml), select a successful run, and download your platform's artifact. Extract the outer GitHub ZIP. Place **com.hydrogendeco.editor.geode** in the Geode mods directory and restart GD. Keep the inner .geode file intact. Both packages use the same filename and contain different native binaries.

This is a standalone sideloaded mod. The Geode SDK warns that substantially AI-generated mods are ineligible for the Geode Index.

## First run

1. Back up your level. Open the editor, stop playtesting, unlock layer 10 and tap **Hydrogen** near the top center.
2. Open **Settings**. Enter a base URL including any version path, the model ID exposed by your server, and an optional API key. Tap **Test Connection**, check the HTTP code and latency, then **Save Settings**. This test makes a real chat request. **Details** opens the complete status text.
3. Choose a preset or describe materials, lighting, depth, and mood. Begin with **Current Slice** and **Low**. The slice centers on your editor camera. Custom ranges use GD units, include the left endpoint and exclude the right. Full Level covers the outermost layer 0 object centers plus 15 units at each end.
4. **Generate** first requests a style contract, then a draft per slice. Turn on **Persistent** for visual critique. This requires image input support. Closing the popup leaves generation running in the editor. Avoid changing the layout, playing the level or editing generated groups during a run.
5. **Pause** cancels an in-flight request and leaves the last completed pass on disk. **Resume** reuses that checkpoint. A cancelled request can still incur provider charges. **Stop & Keep Best** restores the highest-scored render in each started slice, retaining an unscored draft if necessary.
6. Inspect the result, then **Accept** and save your level normally in GD. Accept does not force a game save. **Undo AI Deco** uses the mod's own rollback records, separate from GD history. The latest accepted run remains undoable until a new contract replaces its checkpoint. Starting a new run keeps the older accepted decoration.

## Provider setup

| Provider | Example Base URL |
| --- | --- |
| Ollama | http://127.0.0.1:11434/v1 |
| LM Studio | http://127.0.0.1:1234/v1 |
| vLLM | http://127.0.0.1:8000/v1 |
| Custom API | https://example.org/v1 |

The client appends `/chat/completions` after removing trailing slashes. On Android, 127.0.0.1 is the phone itself. For a server on another machine use its reachable address and a trusted network. Prefer HTTPS, especially for authenticated requests. HTTP transmits credentials and level data in cleartext. Redirects are disabled. Do not put credentials in the URL.

The server must accept `model`, `messages`, `max_tokens`, and `response_format: {"type":"json_object"}`. Disable **Send reasoning_effort** for incompatible servers. Responses must contain a JSON object in `choices[0].message.content`. Markdown fences are tolerated. Provider refusals, timeouts, truncated output, validation failures and insufficient IDs stop generation. Check **Details**, correct the issue and resume. No failed pass is replaced with local geometry.

| Quality | Effort | Token limit | Width | Target objects | Max glow |
| --- | --- | ---: | ---: | ---: | ---: |
| Low | low | 16384 | 600 | 150–300 | 12% |
| Medium | medium | 32768 | 450 | 350–600 | 12% |
| High | high | 65536 | 350 | 700–1200 | 15% |
| Ultra | xhigh | 65536 | 275 | 1200–2000 | 15% |

The lower object count is a target. The upper bound is enforced. Large drafts need a model with a correspondingly large **output** limit and enough context for conversation history, images and subsequent critiques. A server can reject the token limit before generating anything. Connection testing uses the Low request format and does not test vision.

## Generation and storage

- Pass 0 scans layer 0 bounds, portal and speed changes, song settings, and available IDs. BPM is a median estimate from guideline time intervals, or null if there is insufficient evidence. No audio is uploaded.
- The locked contract contains art direction and up to eight colors. Every slice gets its own free group and a private channel per palette slot. If channels run short, reduce the scope. The model addresses logical palette slots, never physical editor groups or channels.
- Pass 1 sends absolute layer 0 coordinates with a 60-unit context margin. Only the catalog's decorative IDs, glow IDs and color trigger 899 are allowed. All solids and hazards are rejected everywhere. Model-generated objects are rebuilt from typed fields on editor layer 10. The mod never accepts a raw level string from the model.
- Passes 2 through N use a 960×540 PNG of the object layer over the background tint, without popup UI. A score describes the image **before** its patch. Reaching the target keeps that render. Below target, a validated patch updates only that slice, including on the last allowed pass. The last patch can therefore be unscored. The default is 4 passes and a target of 9. Pass 0 does not count toward the 2–8 pass limit.
- The worker syncs a per-level JSON checkpoint in the mod save directory and atomically replaces the prior file. It includes the style contract, settings for the run, validated scenes, active text conversation and revision fingerprints. PNGs stay in memory. After a restart, historical images are omitted and the next critique captures a fresh render. Reopen the same unchanged level and use **Resume** if Android stopped GD. Reopening a completed review and accepting restores missing checkpointed slices.
- A level's automatic backup ID identifies the checkpoint. If unavailable, the mod uses a hash of its name, index and audio IDs. Renaming or reordering such a level can prevent lookup. Manually modified groups or channels can block rollback. Keep a separate level backup.
- The base URL, model ID, masked API token and preferences are stored locally with Geode saved values. These are not encrypted. Do not share the save directory. Authenticated calls are blocked while Geode verbose cURL logging is enabled. Disable other HTTP inspection mods when using a private key. Your provider receives prompt text and layout data, plus slice images in Persistent mode. Model calls can be billed.

## Build and verify

GitHub Actions runs the offline tests, then builds both packages independently on pushes to main and manual dispatch. The workflow uses the SDK version from mod.json, pinned bindings and CLI, and the Geode build action. The packaging check verifies metadata, bundled resources, entry point, binary format and architecture before upload.

For offline-behavior tests on a development machine with CMake 3.25+ and a C++23 compiler, run the following commands. The first configure downloads checksum-pinned JSON and PNG headers.

```sh
cmake -S . -B build-tests -DHYDROGEN_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-tests --parallel 2
ctest --test-dir build-tests -V
```

For the Android build, set GEODE_SDK to a 6.1.0 checkout with its matching Android64 binaries, install Geode CLI 4.0.2 with a profile, and set ANDROID_NDK_HOME to NDK r29. See the workflow for the exact bindings revision.

```sh
cmake -S . -B build-android -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-23 -DANDROID_STL=c++_shared \
  -DGEODE_TARGET_PLATFORM=Android64 -DGEODE_DONT_INSTALL_MODS=ON
cmake --build build-android --parallel 3
python3 tests/package.py build-android android64.so
```

For Win64 use the corresponding SDK binaries, LLVM 19+ and a Visual Studio x64 developer shell.

```powershell
cmake -S . -B build-win -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DGEODE_TARGET_PLATFORM=Win64 -DGEODE_DONT_INSTALL_MODS=ON
cmake --build build-win --parallel 3
python tests/package.py build-win dll
```

## In-game release checks

The offline suite uses an in-memory editor and scripted provider responses. Run these additional checks on each target with a disposable level and a configured server.

- Verify the panel and numeric inputs on a narrow screen. Try a missing model, unauthorized key, and an incompatible reasoning setting. Check the error text and confirm no objects appear.
- Place a block, a hazard, a portal and existing groups and colors. Generate a Low slice. Verify layer 0 is unchanged, inspect channel isolation, and playtest. Confirm the same hitboxes and trigger behavior.
- Use a vision model and inspect the image at your own server for framing, orientation and absent UI. Check pause, resume, score stopping, a lower-scored revision and Keep Best.
- Save a partial run, restart GD, resume and check for duplicates. Test undo both before and after acceptance. Reuse a rollback group by hand and confirm the refusal protects the new object.
