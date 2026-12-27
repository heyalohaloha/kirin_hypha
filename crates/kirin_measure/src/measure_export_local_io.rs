/// The caller provides its already-chosen local file sink. No filesystem or
/// network address is accepted here, and the schema cannot carry audio data.
pub fn write_local_json(mut sink: impl Write, doc: &MeasureDocument) -> Result<(), ExportError> {
    // Complete validation and bounded serialization before touching the sink.
    // The application still owns the user's file selection and atomic arrival.
    sink.write_all(&encode_local_json(doc)?)
        .map_err(ExportError::Io)
}

#[path = "measure_export_bounded.rs"]
mod bounded_write;

// Signed sample coordinates are Numbers in the OS reader, not the BigInt
// identifiers (which are serialized with their full u64 precision).
pub(crate) const OS_JSON_EXACT_INTEGER: u64 = (1_u64 << 53) - 1;

pub(crate) fn encode_local_json(doc: &MeasureDocument) -> Result<Vec<u8>, ExportError> {
    validate(doc)?;
    if !sound_lufs_m_contract(doc, false) {
        return Err(ExportError::Invalid);
    }
    // Writer only: a value that varies between takes, or depends on the sound
    // before it, is written as its range or its two values, never as one number.
    // Without that evidence the state is still written, so the save is not lost.
    // Older files that carry a number are read as before.
    let mut output = doc.clone();
    output.pair_name = share_visible_label(&doc.pair_name).to_owned();
    output.condition_name = share_visible_label(&doc.condition_name).to_owned();
    output.judgment = doc.judgment.as_deref().map(share_visible_label).filter(|s| !s.is_empty()).map(str::to_owned);
    for metric in &mut output.results {
        if matches!(metric.state, MeasureState::Varying | MeasureState::History) {
            metric.value = None;
        }
        for point in &mut metric.curve {
            if matches!(point.state, MeasureState::Varying | MeasureState::History) {
                point.value = None;
            }
        }
    }
    bounded_write::encode(&output)
}

// Only the fixed product SOUND plan has this exact contract. Keep the
// older plan IDs untouched; never invent a missing measurement.
fn sound_lufs_m_contract(doc: &MeasureDocument, decoded_json: bool) -> bool {
    if doc.plan.id != "sound-lufs-m" {
        return true;
    }
    if !matches!(doc.source, Source::Sound { .. })
        || doc.plan.duration_samples != (u64::from(doc.sample_rate_hz) * 400).div_ceil(1000)
    {
        return false;
    }
    let value = |id, unit| {
        let metric = doc
            .results
            .iter()
            .find(|row| row.id == id && row.unit == unit)?;
        if metric.state != MeasureState::Measured {
            return None;
        }
        metric.value.filter(|value| value.is_finite())
    };
    let (Some(pre), Some(post), Some(delta)) = (
        value("pre_lufs_m", "LUFS"),
        value("post_lufs_m", "LUFS"),
        value("delta_lu", "LU"),
    ) else {
        return false;
    };
    // The writer furnishes the exact signed subtraction. On reading JSON allow
    // only machine rounding, never a different sign or a non-finite value.
    let expected = post - pre;
    if expected == delta {
        return true;
    }
    if !decoded_json || !expected.is_finite() || expected.signum() != delta.signum() {
        return false;
    }
    let scale = pre.abs().max(post.abs()).max(delta.abs()).max(1.0);
    (expected - delta).abs() <= 8.0 * f64::EPSILON * scale
}

/// Read a single local document through the same version, mode, numerical
/// and per-point state checks as the writer. No file discovery or network.
pub fn read_local_json(source: impl Read) -> Result<MeasureDocument, ExportError> {
    let mut bytes = Vec::new();
    source
        .take(MAX_LOCAL_JSON_BYTES as u64 + 1)
        .read_to_end(&mut bytes)
        .map_err(ExportError::Io)?;
    if bytes.len() > MAX_LOCAL_JSON_BYTES {
        return Err(ExportError::TooLarge);
    }
    let doc = serde_json::from_slice(&bytes).map_err(ExportError::Json)?;
    validate(&doc)?;
    if !sound_lufs_m_contract(&doc, true) {
        return Err(ExportError::Invalid);
    }
    Ok(doc)
}
