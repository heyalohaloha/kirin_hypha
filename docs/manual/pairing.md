# Pairing PRE and POST

POST pairs with one exact PRE instance. Opening POST's window pairs it automatically when exactly
one PRE in the project has no POST (except while recording, and in REAPER when POST can confirm
that PRE is on another track or while the track routing is changing); otherwise choose the PRE under PRE connection. Names are
optional labels and are never used to guess a pair.

[Back to the README](../../README.md#the-full-manual)

A new POST pairs with its PRE automatically, with the exceptions in step 2. A pair is always one exact PRE instance; it is never
inferred from track position or matching names.

1. Insert PRE before the processors and POST after them. If the order is reversed, move the two
   inserts in the DAW; choosing a PRE cannot rearrange the track.
   **PRE only** can show its own measurement. Add POST after processing to compare.
   **POST only** shows its own output; read a difference only after choosing the matching PRE.
   Neither window needs Kirin OS for local observation. Kirin OS is used for its own connected views
   and to open saved MEASURE results. For a first music check, open **POST → MEASURE → SOUND**;
   **AUTO** and **SIGNAL** are separate stopped tests on a dedicated empty track.
   日本語：PREは処理の前、POSTは後です。各単体で測れますが、差を見るときはPOSTで同じトラックのPREを
   選びます。曲を測るならMEASUREのSOUND、停止中の試験は専用の空トラックでAUTO／SIGNALを使います。
2. Open POST's window. If exactly one PRE in the project is not already paired with another POST,
   POST pairs with it, shows **Paired with PRE** and the PRE's name, and offers **Unpair**. After you
   unpair, that POST is not paired automatically again. Opening a saved project never pairs
   automatically. POST also does not pair automatically while the host is recording, or in REAPER
   when POST can confirm that the PRE is on another track (for example, POST on the master track).
   In REAPER the badge then shows **+** and the PRE's name when it fits: check that it is the PRE you mean, then
   click the named badge once to pair. An unnamed PRE also shows **+ PRE**, not a short ID in the badge.
   If it shows only **+ PRE**, use the arrow beside it to open
   **PRE connection** and check the PRE before pairing. If
   a PRE you clicked disappears or changes, POST stays unpaired and shows a notice. If
   **PRE connection** does not open, use the arrow beside the badge to choose the PRE again.
3. Stop playback first to change an existing or pending connection.
   To choose a PRE yourself, click the badge at POST's top right or its arrow, then select
   the intended PRE under **PRE connection**. To disconnect, stop playback and choose **Unpair** under **PRE connection**.
4. POST keeps that exact PRE identity and begins displaying Δ values.

The badge shows the pair at a glance: **NO PRE** when unpaired, **+** and the PRE's name when one PRE
is available (click it to pair), and **PRE** with its name when paired. When the name does not fit, or
the PRE is itself named PRE, the badge shows **+ PRE**; hover over it to read the name, then use the
arrow beside it to open **PRE connection** and check the PRE before pairing.

Giving PRE a name such as `Mix`, `Drum`, or `Vocal` makes the menu easier to scan, but naming is
optional. Type up to 16 printable ASCII characters, including spaces. An unnamed PRE can still be selected by
its exact instance identity. POST never accepts a typed pair name or retargets another PRE by name.

When the list cannot show the track or insert position, use **Connection details** to distinguish
which field is missing. A short ID in the list distinguishes an exact instance, not a track or an
insert number. If you cannot tell which instance you want, open the intended PRE in the DAW,
give it a distinct name, and reopen the connection list. Do not connect a PRE based only on its
position in the list.

日本語：**+ PRE** はトラック名やIDではありません。矢印からPREの接続一覧を開き、位置が表示されない候補は **接続の詳細** で確認します。短いIDは個体を見分けるためのもので、トラックや挿入位置を示す番号ではありません。対象が分からなければ、DAWで目的のトラックのPREを開いて別の名前を付け、一覧を開き直します。

When an active PRE or POST is duplicated, the copy receives a different instance identity. Select
the intended PRE again in a copied POST. Saved identities are retained when reopening a session if
no running instance already owns them.

You can use multiple PRE / POST pairs in one project; choose a separate PRE for each POST.
