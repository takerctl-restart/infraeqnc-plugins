# 画面の部品の番号

このフォルダーは、プラグインの画面の部品に振った番号を記録しています。番号は、画面の直しを頼むときに場所や部品を正確に伝えるために使います。以下では、番号の決まりと、番号表示の画像と対応表の作り方を順に述べます。

## 番号の決まり

番号はプラグインごとの JSON ファイル（`spacepan.json`、`tunesampler.json` など）に一行ずつ書かれています。一度付けた番号は変わらず、ほかの部品に使い回すこともありません。新しい部品が見つかると、そのときの最大の番号の次の番号が後ろに足されます。部品がなくなっても行は消さず、その番号は欠番として残ります。

各行の `key` は部品を見分けるための名前で、番号を振る道具が付けます。`name` と `note` は人が読むための説明なので、書き直してかまいません。`key` を書き換えると別の部品として扱われ、新しい番号が付くので注意してください。

## 画像と対応表の作り方

番号表示は、画面の写しを作る道具（`SpacePanShot` など、プラグイン名に `Shot` を付けたもの）で作ります。どれも配布するプラグインには含まれません。部品の位置は各プラグインの `Tests/Parts.h` が拾い、枠と番号は `shared/Tests/PartMap.h` が描きます。画面のソースの `friend struct PartMapAccess;` は、この道具がグラフの中に描いた部品の位置を読むための宣言で、プラグインの見た目や動作には関わりません。

次の手順で作ります。出力先には、`<名前>-parts.png` と `<名前>-parts.md` が書き出されます。

```
cmake --build build --config Release --target SpacePanShot ClearDriveShot
build/plugins/SpacePan/SpacePanShot_artefacts/Release/SpacePanShot.exe --parts tools/parts/spacepan.json <出力先> 2
build/plugins/ClearDrive/ClearDriveShot_artefacts/Release/ClearDriveShot.exe --parts tools/parts/cleardrive.json <出力先>
build/plugins/RelativeComp/RelativeCompShot_artefacts/Release/RelativeCompShot.exe <出力先> --parts tools/parts/relativecomp.json
build/plugins/TuneSampler/TuneSamplerShot_artefacts/Release/TuneSamplerShot.exe <出力先> --parts tools/parts/tunesampler.json <ARIA の画面がある SFZ> <SoundFont> <音源のフォルダー>
build/plugins/PlainReverb/PlainReverbShot_artefacts/Release/PlainReverbShot.exe <出力先> --parts tools/parts/plainreverb.json <鳴らす WAV> <秒数>
build/plugins/PlainDelay/PlainDelayShot_artefacts/Release/PlainDelayShot.exe <出力先> --parts tools/parts/plaindelay.json <鳴らす WAV> <秒数>
build/plugins/PlainEQ/PlainEQShot_artefacts/Release/PlainEQShot.exe <出力先> --parts tools/parts/plaineq.json <鳴らす WAV> <秒数>
```

SpacePan の最後の数字は Path の種類で、0 が Free、1 が Circle、2 が Line です。対応表は Line で作り、Circle のときだけ出る部品には、その旨を書いてあります。

RelativeComp と TuneSampler は、状態ごとに画像を分けて書き出します。TuneSampler は、渡したフォルダーを音源の登録先（`APPDATA` の中の `library.json`）に書き加えるので、`APPDATA` を別の場所に向けてから実行してください。音源が自分で持っているつまみは音源ごとに違うため、作者の画面は全体で一つの部品、一覧のつまみは一つの番号で代表させています。

道具が新しい部品を見つけると、`new part` と表示して JSON に行を足します。その場合は、`Tests/Parts.h` に名前と拾い方を書くか、JSON の `name` を書き直してください。画面に部品を足したのに `Tests/Parts.h` を直していなくても、その部品には `unlisted:` で始まる名前で番号が付きます。
