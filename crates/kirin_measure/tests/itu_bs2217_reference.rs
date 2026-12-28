//! Rep. ITU-R BS.2217-2: the 19 official mono/stereo case files, measure from frame zero.
//! This does not evaluate live-offset readings, non-native rates, or surround.
#[allow(dead_code)]
#[path = "support/ebu_v05.rs"]
mod support;

use hound::{SampleFormat, WavReader};
use sha2::{Digest, Sha256};
use std::{fs::File, io::Read, path::PathBuf};
use zip::ZipArchive;

struct Case {
    id: &'static str,
    archive: &'static str,
    archive_sha: &'static str,
    member: &'static str,
    wav_sha: &'static str,
    channels: u16,
    frames: u64,
    expected_lkfs: f64,
}

// Only file-based expected values from the official report. The WAVs stay out of Git.
const CASES: &[Case] = &[
    Case {
        id: "gate.rel",
        archive: "1770-2_Comp_RelGateTest.zip",
        archive_sha: "f1958edae25b16f0df7b2b47013de9ad398278b8b2031a9be17cb880013a9ec6",
        member: "1770-2_Comp_RelGateTest.wav",
        wav_sha: "39b6ec1f20ec5b4f07da7c5473f0aae06a7e63c7ea81e0a13b9773cbf0c71a81",
        channels: 2,
        frames: 192000,
        expected_lkfs: -10.0,
    },
    Case {
        id: "gate.abs",
        archive: "1770-2_Comp_AbsGateTest.zip",
        archive_sha: "a060a2c58bd29b4793faa6a9e6301e42052248a15a3004dfba7a9d5467f4d96e",
        member: "1770-2_Comp_AbsGateTest.wav",
        wav_sha: "3abc54a67fc1a743d7a4b86a0c8b37e14e51928a6bfb099de3c2476afb74c120",
        channels: 2,
        frames: 192000,
        expected_lkfs: -69.5,
    },
    Case {
        id: "tone.23.0025",
        archive: "1770-2_Comp_23LKFS_25Hz_2ch.zip",
        archive_sha: "f616b6b846a3fae805093b2b8403256ab16521b3e18ca0950e689a4b926e6093",
        member: "1770-2_Comp_23LKFS_25Hz_2ch.wav",
        wav_sha: "efc2ecba4d60cc916b9a07210f0dee17d9eefc87df992b83c0be650bda3c05f5",
        channels: 2,
        frames: 1392001,
        expected_lkfs: -23.0,
    },
    Case {
        id: "tone.23.0100",
        archive: "1770-2_Comp_23LKFS_100Hz_2ch.zip",
        archive_sha: "b9aaa1f928e31a0af8c2edc2a15fe5ed9e5ee0bd0c9e97352ff72f1ab5406280",
        member: "1770-2_Comp_23LKFS_100Hz_2ch.wav",
        wav_sha: "3b3a47b804e0d10b4ede90f329e4c045f9cdb42ae071269c72b02cbf269f4c35",
        channels: 2,
        frames: 1392001,
        expected_lkfs: -23.0,
    },
    Case {
        id: "tone.23.0500",
        archive: "1770-2_Comp_23LKFS_500Hz_2ch.zip",
        archive_sha: "f15dd491c7c9f5359f7202fe659c35b15620b7c7e8044b43a685a32c952d59e8",
        member: "1770-2_Comp_23LKFS_500Hz_2ch.wav",
        wav_sha: "ad7e4fea350130f5229395af4b81b6ff1b81eb525c064dab724d920186eb2069",
        channels: 2,
        frames: 1392001,
        expected_lkfs: -23.0,
    },
    Case {
        id: "tone.23.1000",
        archive: "1770-2_Comp_23LKFS_1000Hz_2ch.zip",
        archive_sha: "aa00945bf2fb7593dfd4ee17f8eed00edabd7ce39ba434b8747b3e61a56b4296",
        member: "1770-2_Comp_23LKFS_1000Hz_2ch.wav",
        wav_sha: "dbb1d5234bcffad3e8f3ebf29663d2d04d8ed8629b50dd41fdc6be9d20b53924",
        channels: 2,
        frames: 1392001,
        expected_lkfs: -23.0,
    },
    Case {
        id: "tone.23.2000",
        archive: "1770-2_Comp_23LKFS_2000Hz_2ch.zip",
        archive_sha: "fb8442e8d1d2e492834b5c9fb16a17ba5f5da229e360c36f1b648883e0ba3700",
        member: "1770-2_Comp_23LKFS_2000Hz_2ch.wav",
        wav_sha: "864c3b6b474db45fe4eecb08f967fc9b7e137f13ec4413807d76bf6f24c0447f",
        channels: 2,
        frames: 1392001,
        expected_lkfs: -23.0,
    },
    Case {
        id: "tone.23.10000",
        archive: "1770-2_Comp_23LKFS_10000Hz_2ch.zip",
        archive_sha: "52a56dc8a9e29a1cdb33987bb6b073ed241702d7f4680fbd4444c5d228651cbc",
        member: "1770-2_Comp_23LKFS_10000Hz_2ch.wav",
        wav_sha: "5366f09b684fae85cb24ba5ea842d3fb890633901ef5dfb21f1a48b1275c5a82",
        channels: 2,
        frames: 1392001,
        expected_lkfs: -23.0,
    },
    Case {
        id: "tone.24.0025",
        archive: "1770-2_Comp_24LKFS_25Hz_2ch.zip",
        archive_sha: "15bd4c5a3f132363a2891d068b66c016c6aaecc252ecd1853ada4e744a803437",
        member: "1770-2_Comp_24LKFS_25Hz_2ch.wav",
        wav_sha: "8b4b450513ff4ca97fa6d7e13ee3c7ddae6d09e3cbb1fa7661114ff83e08b5f5",
        channels: 2,
        frames: 1392001,
        expected_lkfs: -24.0,
    },
    Case {
        id: "tone.24.0100",
        archive: "1770-2_Comp_24LKFS_100Hz_2ch.zip",
        archive_sha: "0d3c926d2109babd06ee52d8cdebab0f0b74eb0950e3c4dd7ebc9b89a31c91fb",
        member: "1770-2_Comp_24LKFS_100Hz_2ch.wav",
        wav_sha: "ca6aa1f2526b7f69e7e7d2f535a461cfa4f5fbb6bf5f9c751814904943bee60c",
        channels: 2,
        frames: 1392001,
        expected_lkfs: -24.0,
    },
    Case {
        id: "tone.24.0500",
        archive: "1770-2_Comp_24LKFS_500Hz_2ch.zip",
        archive_sha: "3a2be685077d3a106335e4ca3968d6b64694ad1cd5a1463cdced4825a07fcc62",
        member: "1770-2_Comp_24LKFS_500Hz_2ch.wav",
        wav_sha: "d524338200c4ac4dd9c0b58a8a5edd4f06e3fea677f02b42aa2aed4e6459c106",
        channels: 2,
        frames: 1392001,
        expected_lkfs: -24.0,
    },
    Case {
        id: "tone.24.1000",
        archive: "1770-2_Comp_24LKFS_1000Hz_2ch.zip",
        archive_sha: "550aad69dba7aaca64334d94f40093db2b9ddc8e38c46c91a5c8a223f8c0c22e",
        member: "1770-2_Comp_24LKFS_1000Hz_2ch.wav",
        wav_sha: "4a5bd6197e0ff8993389518be97f9ecaf49d5edcee8cd588a807b3905064da54",
        channels: 2,
        frames: 1392001,
        expected_lkfs: -24.0,
    },
    Case {
        id: "tone.24.2000",
        archive: "1770-2_Comp_24LKFS_2000Hz_2ch.zip",
        archive_sha: "894ae22077ced5dfa7c549842cf95bd964a9cfb97c5146e408c5b447059e9bd9",
        member: "1770-2_Comp_24LKFS_2000Hz_2ch.wav",
        wav_sha: "a0de7f176f410a7dafd98c6fdd8c8330348c40afa8542113cfa39601408b0258",
        channels: 2,
        frames: 1392001,
        expected_lkfs: -24.0,
    },
    Case {
        id: "tone.24.10000",
        archive: "1770-2_Comp_24LKFS_10000Hz_2ch.zip",
        archive_sha: "986da1dad4688843eae38376c4135003eeb8ae099ab6dd814756264308ace1de",
        member: "1770-2_Comp_24LKFS_10000Hz_2ch.wav",
        wav_sha: "100fe78b0e618a6a02aa3633e9003e4931e23359c284a782d44d806a1ceafb2e",
        channels: 2,
        frames: 1392001,
        expected_lkfs: -24.0,
    },
    Case {
        id: "sweep.18.mono",
        archive: "1770-2_Comp_18LKFS_FrequencySweep.zip",
        archive_sha: "e02715ec2f47f53190513d94837eb5d3f5d95f06e0aed7e4eaa7ba1dac62e644",
        member: "1770-2_Comp_18LKFS_FrequencySweep.wav",
        wav_sha: "f6a86a369c0c5102bb9ccc350ea37f38f0686184e2435f413efec6ed422e1988",
        channels: 1,
        frames: 5760000,
        expected_lkfs: -18.0,
    },
    Case {
        id: "programme.23.mono",
        archive: "1770-2_Conf_Mono_Voice+Music-23LKFS.zip",
        archive_sha: "ae00f463a49183d257440343406490ebed65df2c8184ba1bf18ae4036e42acb8",
        member: "1770-2 Conf Mono Voice+Music-23LKFS.wav",
        wav_sha: "f8b318474b158c9f2ee842f0cfadf58ffcf504ffe8daa172220190d12dd0785b",
        channels: 1,
        frames: 3998849,
        expected_lkfs: -23.0,
    },
    Case {
        id: "programme.24.mono",
        archive: "1770-2_Conf_Mono_Voice+Music-24LKFS.zip",
        archive_sha: "f880bad35e875652a75a2629ed545223eb44cfb782c2bdcd65ba17069058b52c",
        member: "1770-2 Conf Mono Voice+Music-24LKFS.wav",
        wav_sha: "fd7b534e2097601b2393b7e0b84392ee640d869e3d54bd5554a999c3e2da881d",
        channels: 1,
        frames: 3998849,
        expected_lkfs: -24.0,
    },
    Case {
        id: "programme.23.stereo",
        archive: "1770-2_Conf_Stereo_VinL+R-23LKFS.zip",
        archive_sha: "c22f22651e4a4daace6678396ab3d6a7cbf1cb13731182b94cf141a6fdb604dd",
        member: "1770-2 Conf Stereo VinL+R-23LKFS.wav",
        wav_sha: "3ff26c997d838aff36b4319f9e0a673c0b51fe26722ecb0153887b66f38c296f",
        channels: 2,
        frames: 3991527,
        expected_lkfs: -23.0,
    },
    Case {
        id: "programme.24.stereo",
        archive: "1770-2_Conf_Stereo_VinL+R-24LKFS.zip",
        archive_sha: "518c5d5a9184b28336949d57826b2be780d1ec3d3ab058a88e392e84282c9105",
        member: "1770-2 Conf Stereo VinL+R-24LKFS.wav",
        wav_sha: "eaa3eff1f4aec58dbcd0d0ece25efb8576bed6c11c293bce237566cc78970ed0",
        channels: 2,
        frames: 3991527,
        expected_lkfs: -24.0,
    },
];

#[test]
#[ignore = "requires the verified official ITU-R BS.2217-2 local ZIPs"]
fn all_19_native_mono_stereo_file_based_i() {
    let root = PathBuf::from(
        std::env::var_os("KIRIN_ITU_BS2217_ZIPS")
            .expect("set KIRIN_ITU_BS2217_ZIPS to the directory containing the exact 19 ZIPs"),
    );
    assert_eq!(CASES.len(), 19);
    let accepted =
        |value: f64, expected: f64| value.is_finite() && (value - expected).abs() <= 0.1 + 1.0e-12;
    assert!(!accepted(-8.0, -10.0), "must reject a wrong relative gate");
    assert!(
        !accepted(-73.0, -69.5),
        "must reject a missing absolute gate"
    );
    for case in CASES {
        let path = root.join(case.archive);
        assert_eq!(
            support::archive_sha256(&path),
            case.archive_sha,
            "{} ZIP SHA",
            case.id
        );
        let mut zip =
            ZipArchive::new(File::open(&path).expect("open verified ZIP")).expect("decode ZIP");
        let mut bytes = Vec::new();
        zip.by_name(case.member)
            .expect("verified member exists")
            .read_to_end(&mut bytes)
            .expect("read WAV");
        assert_eq!(
            format!("{:x}", Sha256::digest(&bytes)),
            case.wav_sha,
            "{} WAV SHA",
            case.id
        );
        let reader = WavReader::new(std::io::Cursor::new(bytes)).expect("open confirmed WAV");
        let fmt = reader.spec();
        assert_eq!(
            (
                fmt.sample_rate,
                fmt.channels,
                fmt.bits_per_sample,
                fmt.sample_format
            ),
            (48_000, case.channels, 16, SampleFormat::Int),
            "{} PCM identity",
            case.id
        );
        assert_eq!(
            u64::from(reader.duration()),
            case.frames,
            "{} source frames",
            case.id
        );

        let result = support::measure(&path, case.member);
        assert_eq!(
            (result.sample_rate, result.channels),
            (48_000, usize::from(case.channels))
        );
        assert_eq!(result.source_frames, case.frames);
        assert_eq!(
            result.observed_frames,
            case.frames / 4_800 * 4_800,
            "{} only complete 100 ms observer frames, not decoded length",
            case.id
        );
        for (scope, value) in [
            ("DIRECT_FULL_FILE", result.reference_i),
            ("ENGINE", result.hypha.lufs_i),
        ] {
            let numeric = value.filter(|x| x.is_finite());
            let text = numeric
                .map(|x| format!("{x:.12}"))
                .unwrap_or_else(|| "NA".to_string());
            let gate = match numeric {
                Some(v) if accepted(v, case.expected_lkfs) => "WITHIN",
                Some(_) => "OUTSIDE",
                None => "NO_NUMERIC_VALUE",
            };
            println!(
                "ITU_FILE_I_GATE\t{}\t{}\t{}ch\t{}\t{}\t{:.1}\t{:.1}\t{}",
                case.id,
                scope,
                result.channels,
                result.source_frames,
                text,
                case.expected_lkfs - 0.1,
                case.expected_lkfs + 0.1,
                gate
            );
        }
        let exact = result
            .reference_i
            .expect("direct full-input reference I must be numeric");
        assert!(
            accepted(exact, case.expected_lkfs),
            "{} file reference I={exact} expected {} ±0.1 LKFS",
            case.id,
            case.expected_lkfs
        );
        let engine = result.hypha.lufs_i.expect("engine I must be numeric");
        assert!(
            accepted(engine, case.expected_lkfs),
            "{} engine tendered-input I={engine} expected {} ±0.1 LKFS",
            case.id,
            case.expected_lkfs
        );
        println!("ITU_FILE_I\t{}\tinput_start_frame=0\t{}Hz\t{}ch\tdecoded_frames={}\tobserver_frames={}\tengine_I={:.9}\tdirect_full_file_I={:.9}\texpected={:.1}",
                 case.id, result.sample_rate, result.channels, result.source_frames, result.observed_frames, engine, exact, case.expected_lkfs);
    }
    println!("ITU_FILE_I_GATE_COMPLETE\t19\tfile-based I only; no live offset, surround, or other metrics scored");
}
