# AUTO progress and saved history / AUTOの進み方と保存済みの履歴

<a id="auto-progress-en"></a>
## Progress, interruption and saved history

- **Plan** is the approximate duration of the chosen series. **Estimated time left** describes the current measurement, not its original plan or an earlier trial. **Time left: updating** means there is no usable current estimate. A missing estimate does not tell you whether a measurement will continue.
- **Run interrupted** or **Partial** means this trial did not finish. Use **Resume** only if the current Hypha screen offers it. Reopening the plug-in or viewing a saved result in Kirin OS does not resume the measurement.
- An exported AUTO result can contain items from more than one trial. Its earlier trial numbers describe where those saved items were measured. They do not tell you which action resumed measurement or whether anything is running now. Keep the original for review rather than copying earlier readings into the current run.

- For a 1 kHz static step, two consecutive 100 ms windows are compared at the end of its measurement: 1 second for quieter steps, 2 seconds for steps at or above −15 dBFS. Under 0.01 dB is settled; 0.01 to under 0.05 dB is nearly settled (reference only); 0.05 dB or more is still moving. In the CSV, **reference** marks a reference result, and **still_moving** marks a last-window observation that is not a settled measurement.

<a id="auto-progress-ja"></a>
## 進み方・途中結果・保存済みの履歴

- **予定**は選んだ計画にかかる時間の目安です。**残り時間の目安**は現在の測定の見積りで、当初の予定や以前の試行の値とは異なります。**残り時間更新中**と表示された場合は、現在の見積りが出ていません。この表示だけでは、測定が続くかどうかは分かりません。
- **途中で停止**は、その試行が完了していないことを示します。**続きから測定**が現在のHyphaの画面に表示され、使える場合だけ選べます。プラグインを開き直したり、Kirin OSで保存済みの結果を見たりしても、測定は再開しません。
- 保存したAUTO結果に複数の試行の項目が含まれることがあります。以前の試行番号は、各項目がどの試行で測定されたかを示します。どうやって測定が再開されたか、今も測定中かどうかは示しません。以前の値を今回の測定値に移さず、元の結果を確認に使います。
- 1 kHzの静的な段では、測定の最後に並ぶ100 msの区間を2つ比較します。−15 dBFS以上は2秒、それより小さい段は1秒です。差が0.01 dB未満なら落ち着いた値、0.01 dB以上0.05 dB未満ならほぼ落ち着いた値（参考）、0.05 dB以上なら「まだ動いています」です。CSVの **reference** は参考値、**still_moving** は落ち着いた測定値ではない最後の区間の観測を示します。
