// Detached contract harness. It is not reachable from the product.
#[cfg(test)]
mod atomic_readback_fixture;
#[cfg(all(test, target_os = "macos"))]
mod macos_owned_file_fixture;
