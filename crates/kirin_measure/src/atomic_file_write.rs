use super::*;

pub(super) fn write_bytes_atomic_inspect<T>(
    path: &Path,
    bytes: &[u8],
    durable: bool,
    inspect: impl Fn(&fs::File) -> io::Result<T>,
) -> io::Result<T> {
    #[cfg(test)]
    pause_atomic_write_if_requested(path);
    // The steady-state write proves the directory exists. Avoid a recursive directory
    // operation on every 100 ms heartbeat; recreate once only if the open reports absence.
    let mut retried_parent = false;
    let mut last_exists: Option<io::Error> = None;
    for _ in 0..16 {
        let tmp = unique_tmp_path(path)?;
        let mut options = OpenOptions::new();
        options.write(true).create_new(true);
        #[cfg(unix)]
        options.mode(0o600);
        match options.open(&tmp) {
            Ok(mut file) => {
                let result = (|| {
                    file.write_all(bytes)?;
                    file.flush()?;
                    if durable {
                        durable::sync_file(&file, &tmp);
                    }
                    let written = inspect(&file)?;
                    drop(file);
                    fs::rename(&tmp, path)?;
                    if durable {
                        durable::sync_parent_directory(path);
                    }
                    Ok(written)
                })();
                if result.is_err() {
                    let _ = fs::remove_file(&tmp);
                }
                return result;
            }
            Err(e) if e.kind() == io::ErrorKind::AlreadyExists => {
                last_exists = Some(e);
            }
            Err(e) if e.kind() == io::ErrorKind::NotFound && !retried_parent => {
                let Some(parent) = path.parent() else {
                    return Err(e);
                };
                if durable {
                    durable::create_dir_all_with(parent, create_private_dir_all)?;
                } else {
                    create_private_dir_all(parent)?;
                }
                retried_parent = true;
            }
            Err(e) => return Err(e),
        }
    }

    Err(last_exists.unwrap_or_else(|| {
        io::Error::new(
            io::ErrorKind::AlreadyExists,
            "could not allocate unique atomic temp path",
        )
    }))
}
