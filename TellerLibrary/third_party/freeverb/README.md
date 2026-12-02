# Freeverb

残響（リバーブ）を作る処理（Schroeder/Moorer型の残響）  

## 取り込み元

Jezar at DreampointのFreeverb（2000年6月版）の`Components`フォルダーを書き換えて使っています。  
元の配布元（`http://www.dreampoint.co.uk`）は閉じているので、配布物のzipの中身を写したGitHubのリポジトリ`sinshu/freeverb`のコミット`cfcea55553fb59ac57ebf2a237f72cad4296f2b0`から取得しました。  
取得したファイルのSHA256は次のとおりです。  

| ファイル | SHA256 |
|:-|:-|
| `readme.txt` | `a7c89f728a4e7a1fa6403c178d8d04f5616e12ef93ffea9ecdc432ca91641851` |
| `Components/allpass.cpp` | `5cdcadb8855a33b551fac602da6644c9a5f65da2c085aff904e6e8796695b722` |
| `Components/allpass.hpp` | `77825a33a634a26be2b5156b17fd6bd309586a44be2210c16e3d38c0209daed0` |
| `Components/comb.cpp` | `685cd34b84b717f270b28e46b2c62a93c120e68986456bf4965d976868ce29f9` |
| `Components/comb.hpp` | `ef032361c1fbfd6db373e55da34dd600d63083f026d72c3192f19e1f44951e85` |
| `Components/denormals.h` | `a95a86fafbe2ad732e44983a0eaa9520f71c2101aba870f3c1362e9739f40ee7` |
| `Components/revmodel.cpp` | `2cd33601408e6754cb7670b0a4dd6e3b6e3b6a72c11e5a3099da3d664761ff38` |
| `Components/revmodel.hpp` | `224779b1a79aeac878e44ddc1582dba192b8bb8a12c0ae2a5af17cfa9f577a99` |
| `Components/tuning.h` | `2fcd1b4e5d7f6d99c64ae1b92a82056e68fe0b73f7078f99ff18e1cc9e00386f` |

## LICENSE

パブリックドメインです。  
各ファイルの先頭に`This code is public domain`とあり、元の`readme.txt`には`Feel free to use the source code for Freeverb in any of your own products, whether they are also available for free, or even if they are commercial - I really don't mind. You may do with the code whatever you wish.`とあります。  
ソースの写しにも、ビルドした実行ファイルにも、表示の義務はありません。出どころが分かるよう、`freeverb.hpp`と`freeverb.cpp`の先頭に元のファイルの先頭のコメントを残しています。  

## 書き換えた部分

- `tuning.h`、`denormals.h`、`comb`、`allpass`、`revmodel`を、`freeverb.hpp`と`freeverb.cpp`の2つにまとめ、名前空間`freeverb`に入れました。クラスと関数の名前は、TellerLibraryの書き方に合わせました（`revmodel`を`RevModel`、`setroomsize()`を`setRoomSize()`など）。
- バッファーを固定長の配列から`std::vector`にしました。`tuning.h`の44100Hz向けの長さを、作るときに渡したサンプリング周波数に合わせて伸縮します。
- `undenormalise`マクロは、`float`のビットを読み替えて調べる未定義動作の書き方だったので、大きさで比べる関数にしました。0にする値の範囲は元と同じです。
- `processreplace()`を`process()`にし、左右を交互に並べたステレオを受け取って、残響の音だけを書くようにしました。元のドライの既定値0で呼んだときと同じ出力です。
- 使っていない`processmix()`、freezeモード、ドライ、各値のゲッターと、ダンプ・ウェット・幅のセッターを外しました。ダンプ・ウェット・幅は元の既定値で固定しています。
- `comb::mute()`で、ローパスフィルターが持ち越す値（`filterstore`）も0にするようにしました。
- 鳴り終わりを調べるために、バッファーと持ち越す値の絶対値の最大を返す`peak()`を足しました。
- 響きの長さを秒数で決める`setDecayTime()`を足しました。`setRoomSize()`の代わりに使い、くし形フィルターの戻す割合を、一番長いくし形フィルターの響きが渡した秒数で60dB小さくなる値にします。
