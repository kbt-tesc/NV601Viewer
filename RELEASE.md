## NV601 Viewer v0.2.2

**RTX Video Super Resolution（RTX VSR）で、1080p・1440p の映像を 4K に拡大できるようになりました。** SDR の NV12 と HDR10 の P010 に対応します。HDR10 は 10bit の PQ / BT.2020 のまま処理します。

1. NVIDIA App の「RTX ビデオエンハンスメント」で **Super Resolution** をオンにします。品質は「自動」で動作を確認しています。
2. Viewer の **F2** で 1080p または 1440p を選び、取り込み形式を **NV12** または **HDR10（P010）** にします。HDR10 を使う場合はゲーム機と Windows の HDR も有効にしてください。
3. **4K 拡大 → RTX VSR** を選び、**適用** または **OK** を押します。「適用」なら設定画面を開いたままオフ・NIS・RTX VSR を比較できます。

鮮鋭度は NIS 専用で、RTX VSR を選ぶと非表示になります。ドライバー設定で Super Resolution がオフと確認できた場合は赤字でお知らせします。タイトルの「要求中」はドライバーへの要求を示します。実際の動作状態は NVIDIA App で確認してください。

4K 入力では拡大を休止します。MJPEG を拡大する場合は NIS を選んでください。

NV601 と RTX 5080 で NV12 の 1080p60・1440p60、P010 の 1080p60・1080p120・1440p60 を短時間確認しました。HDR10 のテスト信号では、補正により明るさがわずかに変化しました。

遅延を調べたい場合は PowerShell で `.\NV601Viewer.exe --debug-mode` を実行してください。この起動時だけ「遅延計測」メニューと F6 が使えます。

**Assets の `NV601Viewer-v0.2.2-windows-x64.zip`** をすべて展開し、`NV601Viewer.exe` を起動してください。[操作マニュアル](https://github.com/kbt-tesc/NV601Viewer/blob/v0.2.2/README.md)

- F2 で映像・デバイス音量・アプリケーション音量・USB 接続速度を確認
- F3 で AI Pixel+ を調整（対応する NEXiCONNector のインストールが必要）
- F4 でボード選択、F8 で常に手前に表示、F11 で全画面
- 4K 144 fps の MJPEG と HDR10 の P010 は別モードです。初期設定の MJPEG には対応する NVIDIA GPU が必要です。

### 配布物の検証

実行ファイルは Windows コード署名なしです。ZIP には GitHub Actions の署名付きビルド来歴があり、SHA-256 は `SHA256SUMS.txt` と照合できます。

```powershell
gh attestation verify .\NV601Viewer-v0.2.2-windows-x64.zip --repo kbt-tesc/NV601Viewer
```

開発クレジット（作者申告）　GPT-6.3 Astra Effort medium
