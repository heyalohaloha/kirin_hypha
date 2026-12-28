import assert from 'node:assert/strict';
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { test } from 'node:test';

const shell = fileURLToPath(new URL('../juce_shell/', import.meta.url)).replaceAll('\\', '/');
const fixture = (qualification, arch) => {
    const dir = mkdtempSync(join(tmpdir(), 'hypha-n874-cmake-'));
    try {
        // Configure only. The fake Cargo is never invoked, and there are no product sources or plug-in tasks.
        const lines = [
            'cmake_minimum_required(VERSION 3.22)', 'project(N874 LANGUAGES CXX)',
            'set(APPLE TRUE)', 'set(WIN32 FALSE)',
            'set(KIRIN_HYPHA_U07Q ' + Number(qualification) + ')',
            'set(CMAKE_OSX_ARCHITECTURES ' + arch + ')',
            'set(_KIRIN_FFI_DEFAULT "${CMAKE_BINARY_DIR}/normal/libkirin_hypha_ffi.a")',
            'set(KIRIN_FFI_LIB "${_KIRIN_FFI_DEFAULT}")',
            'set(KIRIN_CARGO_EXECUTABLE "fixture_cargo")',
            'set(KIRIN_TEST_CARGO "fixture_cargo")',
            'include("' + shell + 'cmake/RustArchive.cmake")',
            'add_custom_target(HyphaBuildIdentity)',
            'file(WRITE "${CMAKE_BINARY_DIR}/fixture.cpp" "int main() { return 0; }")',
            'add_library(KirinU07QBridge INTERFACE)',
            'add_library(juce::juce_recommended_warning_flags INTERFACE IMPORTED)',
            'add_library(KirinHyphaPOST STATIC "${CMAKE_BINARY_DIR}/fixture.cpp")',
            'target_link_libraries(KirinHyphaPOST PRIVATE "${KIRIN_FFI_LIB}" KirinU07QBridge)',
            'add_executable(KirinLiveBlindProductTests "${CMAKE_BINARY_DIR}/fixture.cpp")',
            'target_link_libraries(KirinLiveBlindProductTests PRIVATE KirinHyphaPOST)',
            'set_source_files_properties(src/PluginProcessorLiveComparePin.cpp src/live_compare/LiveComparePin.cpp',
            '  tests/product_wall_clock_test.cpp tests/shipping_wall_clock_test.cpp',
            '  tests/processor_wall_clock_test.cpp tests/reference_rt_probe.cpp PROPERTIES GENERATED TRUE)',
            'include("' + shell + 'cmake/ProductTestClock.cmake")',
            'get_target_property(_fixture KirinLiveBlindProductTests LINK_LIBRARIES)',
            'get_target_property(_processor KirinNativeTestProcessor LINK_LIBRARIES)',
            'get_target_property(_product KirinHyphaPOST LINK_LIBRARIES)',
            'file(WRITE "${CMAKE_BINARY_DIR}/routes" "${_fixture}\n${_processor}\n${_product}\n")',
        ];
        writeFileSync(join(dir, 'CMakeLists.txt'), lines.join('\n'));
        const build = join(dir, 'build');
        const cfg = spawnSync('cmake', ['-S', dir, '-B', build, '-G', 'Unix Makefiles'], { encoding: 'utf8' });
        assert.equal(cfg.status, 0, cfg.stderr || cfg.error?.message);
        return {
            routes: readFileSync(join(build, 'routes'), 'utf8').split('\n'),
            fixtureCargo: readFileSync(join(build, 'CMakeFiles/KirinNativeTestFFI.dir/build.make'), 'utf8'),
            productCargo: readFileSync(join(build, 'CMakeFiles/KirinHyphaRustFFI.dir/build.make'), 'utf8'),
        };
    } finally {
        rmSync(dir, { recursive: true, force: true });
    }
};
for (const [arch, triple] of [['x86_64', 'x86_64-apple-darwin'], ['arm64', 'aarch64-apple-darwin']]) {
    test('private Mac U07Q keeps the product and fixture archives isolated for ' + arch, () => {
        const { routes: [entry, processor, product], fixtureCargo, productCargo } = fixture(true, arch);
        assert.equal(entry, 'KirinNativeTestProcessor');
        assert.match(fixtureCargo, new RegExp(' --target ' + triple + '(?: |\\n)'));
        assert.match(productCargo, new RegExp(' --target ' + triple + '(?: |\\n)'));
        assert.match(processor, new RegExp('/test-rust/' + triple + '/release/libkirin_hypha_ffi[.]a$'));
        assert.doesNotMatch(processor, /\/u07q-rust\//);
        assert.match(product, new RegExp('/u07q-rust/' + triple + '/release/libkirin_hypha_ffi[.]a'));
        assert.doesNotMatch(productCargo, /native-test-support/);
        assert.doesNotMatch(product, /\/test-rust\//);
    });
}
test('Mac non-U07Q keeps its original fixture archive route', () => {
    const { routes: [entry, processor, product], fixtureCargo } = fixture(false, 'x86_64');
    assert.equal(entry, 'KirinNativeTestProcessor');
    assert.match(processor, /\/test-rust\/release\/libkirin_hypha_ffi[.]a$/);
    assert.match(product, /\/normal\/libkirin_hypha_ffi[.]a/);
    assert.doesNotMatch(fixtureCargo, / --target(?: |\n)/);
});
