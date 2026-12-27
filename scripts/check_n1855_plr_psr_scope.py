from pathlib import Path
r=Path(__file__).resolve().parents[1]
src=(r/'crates/kirin_measure/src/meter_session_snapshot.rs').read_text()
assert '.zip(self.summary.lufs_i)' in src and '.map(|(peak, integrated)| peak - integrated)' in src
en=(r/'docs/manual/observation_domains.md').read_text()
ja=(r/'docs/manual/observation_domains.ja.md').read_text()
assert 'PLR instead uses MAX TP minus LUFS-I' in en
assert 'リセット以降に測定した最大TP − LUFS-I' in ja
assert '同じ3秒の最大True Peak − LUFS-S' in ja
print('N1855 PLR/PSR scope matches source')
