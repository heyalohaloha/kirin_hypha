# Existing Record files and Kirin OS

Updating Hypha does not delete previously saved Record files. New project recordings are made in
your DAW. The former in-plug-in NOTE entry is not offered. Hypha's live meters and local PRE/POST Blind Compare do not require Kirin OS.

[Back to the README](../../README.md#the-full-manual)

## New recording or a previous file?

To make a new recording, use the DAW's Record control. The Record files described here are
from earlier Hypha versions. A meter, a Stop control visible during recording, or opening
Kirin OS Drop Result is not evidence that a recording was saved.

**日本語：** 新規録音はDAWの録音操作で行います。ここで扱う **Record** は、旧版で保存した **.kirin** です。
旧Record向けのNOTE操作は表示しません。メーターや録音時の停止ボタンが表示されても、ファイルが保存されたことにはなりません。

## Find a previously saved file

Look for the saved `.kirin` on disk. An existing file may contain the recorded audio and its
`plugin_data`. A stopped meter or a diagnostic file does not prove that a usable recording exists.
If the writer reported dropped samples, refer to the record's incomplete flag and count.

Kirin OS 1.8.0 does not show these old records in Drop Result. Reopening that screen does not import
them or turn them into a MEASURE result. Keep the original files if you need to refer to them.

A file ending in `.kirin` is not by itself proof that recording finished. If it is unreadable,
truncated or marked incomplete, keep it unchanged and use a separate copy for inspection.
Do not rename it to `.hyphameasure` or overwrite it with a new measurement. Hypha 1.1.60 does
not offer a new recording or repair action for these files.

**日本語：** 旧版で保存した記録はそのまま残ります。ファイル名が `.kirin` で終わっていても、
記録が完了したとは限りません。読めない、途中で切れている、または「不完全」とある場合は、
元ファイルを変更せず、確認にはコピーを使います。Kirin OS 1.8.0のDrop Resultでは
旧記録は表示されません。測定結果の拡張子に変更して開き直さないようにします。
