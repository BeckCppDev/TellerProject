# smbPitchShift

長さを変えずに音の高さを変える処理（短時間フーリエ変換による位相ボコーダー）  

## 取り込み元

Stephan M. Bernseeの`smbPitchShift.cpp`のバージョン1.2を書き換えて使っています。  
取得元は`http://blogs.zynaptiq.com/bernsee/repo/smbPitchShift.cpp`で、取得したファイルのSHA256は`0ebcb57f58fbc5c023279af4d5163c6c62989a0c38a040771b00bd614dcc55b6`です。  

## LICENSE

The Wide Open License（WOL）です。  
ソースの写しには、著作権表示とライセンス文を残す必要があります。`smbPitchShift.hpp`と`smbPitchShift.cpp`の先頭に、元のファイルの先頭のコメントをそのまま残しています。  
ビルドした実行ファイルには、表示の義務はありません。  

## 書き換えた部分

- 関数内の`static`変数に持っていた状態を、`smb::PitchShifter`のインスタンスごとに持つようにしました。音ごと、左右のチャンネルごとに別々に処理できます。
- 入力を溜めて1サンプルずつ出す処理を外し、1フレームを渡して処理する`processFrame()`にしました。溜める処理は`TellerLibrary/impl/Audio/PitchStage.cpp`にあります。
- 高さを変えないときに元の1.5倍の大きさになっていたので、合成の倍率に2/3を掛けました。
- 合成の位相を積み上げるたびに±πの範囲へ戻し、長く鳴らしても精度が落ちないようにしました。
- ハン窓をフレームごとではなく、作るときに1回だけ求めるようにしました。
- `smbAtan2()`は使っていないので外しました。
