fn check_wrapper_parity(failures: &mut Vec<String>, measurement: &Measurement) {
    for (metric, hypha, reference) in [
        (
            "I parity",
            measurement.hypha.lufs_i,
            measurement.reference_i,
        ),
        (
            "LRA parity",
            measurement.hypha.lra,
            measurement.reference_lra,
        ),
        (
            "Max TP parity",
            measurement.hypha.max_true_peak,
            measurement.reference_max_true_peak,
        ),
    ] {
        match (hypha, reference) {
            (Some(hypha), Some(reference)) if (hypha - reference).abs() <= WRAPPER_TOLERANCE => {}
            (None, None) => {}
            // seq-3341-13 is a max-loudness case with no official LRA expectation: the
            // product's "—" there is listed, and counted neither as a pass nor as a failure.
            (None, Some(_))
                if metric == "LRA parity" && measurement.name.starts_with("seq-3341-13-") =>
            {
                println!("EBU_V05_NO_EXPECTATION\t{}\tLRA\t---", measurement.name);
            }
            _ => failures.push(format!(
                "{}: {metric} Hypha={} reference={}",
                measurement.name,
                fmt(hypha),
                fmt(reference)
            )),
        }
    }
}
