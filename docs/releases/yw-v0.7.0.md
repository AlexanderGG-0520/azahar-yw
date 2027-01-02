# Azahar YW Compatibility Fork v0.7.0 (prerelease)

## Performance and stability

- Reduced high-frequency HOME-HANDOFF diagnostic logging by default. Detailed trace output is available with `AZAHAR_YW_QA_HOME_HANDOFF_TRACE=1`.
- Added Surface Cache lifecycle improvements and opt-in Vulkan scheduler profiling.
- Compared v0.7.0 with v0.6.4 using the same Yo-kai Watch 2: Shinuchi movie and Vulkan/OpenGL at 6x internal resolution. Five alternating runs per renderer completed without movie input-sync errors.
- Results were mixed: OpenGL frame-processing percentiles improved by about 1.7–2.3% in this workload; Vulkan P50 improved by 6.14%, while Vulkan P95/P99 were about 2% slower. These measurements do not establish a general FPS improvement or eliminate stutter.

## Automation and QA

- Added isolated-run controls for HOME Menu boot, fullscreen state, and movie recording/playback.
- Added path validation and storage isolation checks for QA runs.
- Release validation builds cover Windows, macOS, Linux AppImages, Android, and Arch Linux package validation.

## Known limitations

- Fullscreen brightness flicker has been reported with both v0.6.4 and the development build. Its cause is unresolved.
- Real-game final regression checks for several features remain incomplete. See the Phase 11 QA checklist before treating this prerelease as fully validated.

## Validation

- Release dry-run builds and payload verification must pass before publication.
- No release is published by this dry-run.

---

## 日本語

### 性能・安定性

- HOME-HANDOFFの高頻度な診断ログを既定で抑制しました。詳細ログは `AZAHAR_YW_QA_HOME_HANDOFF_TRACE=1` で有効化できます。
- Surface Cacheのライフサイクル改善と、Vulkan Schedulerの任意プロファイリングを追加しました。
- 妖怪ウォッチ2 真打の同一Movieを使い、内部解像度6倍でv0.6.4とv0.7.0をVulkan・OpenGLそれぞれ5回ずつ交互に比較しました。全試行でMovieが完了し、入力同期エラーはありませんでした。
- 結果は混在しています。この条件ではOpenGLのフレーム処理時間パーセンタイルが約1.7〜2.3%改善し、VulkanのP50は6.14%改善しました。一方、VulkanのP95/P99は約2%悪化しています。一般的なFPS向上やスタッター解消を示す結果ではありません。

### 自動化・QA

- 隔離run向けにHOME Menu起動、フルスクリーン状態確認、Movie録画・再生の制御を追加しました。
- QA実行時のパス検証とストレージ隔離チェックを追加しました。
- Release検証ではWindows、macOS、Linux AppImage、Android、Arch Linuxパッケージを対象にします。

### 既知の制限

- フルスクリーン時の明るさのちらつきはv0.6.4と開発版の両方で報告されています。原因は未特定です。
- 一部機能の実ゲーム最終回帰QAは未完了です。正式な検証済み版として扱う前にPhase 11 QAチェックリストを確認してください。

### 検証

- 公開前にRelease dry-runの全ビルドと成果物検証が成功する必要があります。
- このdry-runではリリースを公開しません。
