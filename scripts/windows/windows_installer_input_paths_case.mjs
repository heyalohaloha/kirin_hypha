export function registerInstallerInputPathCase({ assert, test, parseBuildArgs }) {
  test('package input folders must be intentional; spaces and long names are preserved', () => {
    for (const option of ['--artifact-dir', '--aax-artifact-dir', '--output-dir', '--legal-dir']) {
      for (const args of [[option], [option, ''], [option, ' '], [option, '--help']]) {
        assert.throws(() => parseBuildArgs(args), {message: option + ' requires a value'});
      }
    }
    const long = 'C:\\Kirin QA\\' + 'nested folder\\'.repeat(24) + 'payload';
    const paths = parseBuildArgs(['--artifact-dir','C:\\Kirin QA\\build',
                                 '--aax-artifact-dir',long,'--output-dir', long,
                                 '--legal-dir','C:\\Kirin QA\\legal']);
    assert.equal(paths.artifactDir,'C:\\Kirin QA\\build');
    assert.equal(paths.aaxArtifactDir,long);
    assert.equal(paths.outputDir,long);
    assert.equal(paths.legalDir,'C:\\Kirin QA\\legal');
    assert.ok(paths.outputDir.length > 260); // parser only, not Windows MAX_PATH/ISCC proof
    assert.equal(parseBuildArgs(['--help']).help,true);
  });
}
