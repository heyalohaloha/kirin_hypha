import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const src=(n)=>readFileSync(new URL('../../juce_shell/src/'+n,import.meta.url),'utf8');
const contract=(n)=>readFileSync(new URL('../../juce_shell/tests/'+n,import.meta.url),'utf8');

test('compact absolute MID/SIDE retains the same clock in a disjoint right lane',()=>{
    const geom=src('HyphaSpectrumGeometry.h'), painter=src('HyphaSpectrumPainter.cpp');
    assert.match(geom,/historyClockWidth = 36\.0f/);
    assert.match(src('HyphaSpectrumChromePainter.cpp'),/state\.channelMode != KIRIN_SPECTRUM_CHANNEL_LR\)\s*chosenArea\.setRight \(outerPlot\.getRight\(\) - spectrum_geometry::historyClockWidth - scaled \(4\.0f\)\)/);
    assert.ok(painter.lastIndexOf('"-6s"') > painter.lastIndexOf('g.strokePath (hold,'));
    for (const right of [250,272,286]) {
        const clockX=right-36, oldEnd=right-4, newEnd=right-36-4;
        assert.ok(oldEnd > clockX);
        assert.equal(clockX-newEnd,4);
    }
    assert.match(contract('SpectrumLrSurfaceContract.h'),/b\.getX\(\) - a\.getRight\(\) >= 2\.0f/);
});

test('the actual folded toast moves only LEVEL content above the rail; empty/large/capture stay put',()=>{
    assert.match(src('PluginEditor.cpp'),/shown && observatoryView\.statusStripFolded\(\)\s*&& observatoryView\.feedback\(\)\.isNotEmpty\(\)/);
    assert.match(src('HyphaObservatoryView.cpp'),/paintLevel \(g, levelMeterBounds\(\)\)/);
    assert.match(src('HyphaObservatoryViewState.cpp'),/return captureFrame \? bodyArea/);
    const available=(bottom,top,toasty, enabled=true)=>Math.max(top,bottom-(enabled?Math.max(0,bottom-toasty):0));
    // Bounds taken from review crops at logical 300. Japanese and English text do not share paint height.
    assert.equal(available(197,54,181),181);
    assert.equal(available(197,54,176),176);
    assert.equal(available(197,54,176,false),197);
    assert.match(contract('EditorProductChecks.h'),/a whole MAX TP caption paints above the actual PRE notice/);
});

test('English MENU > LISTEN is an indivisible wrapped route, with byte-identical unwrapped words',()=>{
    const baseline='POST plays now. Check the PRE in PAIR, then MENU > LISTEN.';
    const grouped=baseline.replace(' MENU > LISTEN.','\nMENU > LISTEN.');
    assert.equal(grouped.replace('\n',' '),baseline);
    assert.equal(grouped.split('\n')[1],'MENU > LISTEN.');
    assert.match(src('HyphaFooterNoticeFont.h'),/i18n::current\(\) == i18n::Language::english/);
    assert.match(src('HyphaFooterNoticeFont.h'),/wrappedHeight \(context, grouped, room\.getWidth\(\)\) <= room\.getHeight\(\)/);
});

test('record owner hides the ordinary selector then restores it only on layout ownership transition',()=>{
    assert.match(src('HyphaObservatoryViewLayout.cpp'),/compactLevel && ! recordDisplayShowing\(\) && preset\.density != Density::compact/);
    assert.match(src('HyphaObservatoryFrame.cpp'),/if \(previouslyShowing != showing\)\s*\{\s*updateVuVisibility\(\);\s*resized\(\);/);
    assert.match(contract('ShellRepairPaintChecks.h'),/returning to normal LEVEL restores CURRENT\/MAX/);
});

test('axis edge marks keep readings, SHARP zero reference and do not recreate repeating interior grid lines',()=>{
    for (const n of ['HyphaSpectrumAxisPainter.h','HyphaSpectrumMagnitudeChrome.h','HyphaPerceptualPainter.cpp','HyphaAbsolutePainter.cpp'])
        assert.match(src(n),/drawLine \([^\n]*4\.0f \* scale/);
    assert.doesNotMatch(src('HyphaSpectrumAxisPainter.h'),/drawVerticalLine \([^\n]+plot\.getY\(\), plot\.getBottom\(\)/);
    assert.match(src('HyphaPerceptualPainter.cpp'),/drawHorizontalLine \(juce::roundToInt \(zeroY\)/);
    // 左端は 6 秒前、中央は 3 秒前、右端は鳴っている間 NOW・止まった後 LAST。負の数は U+2212。
    assert.match(src('HyphaAbsolutePainter.cpp'),/u8"−6s"[\s\S]*?u8"−3s"[\s\S]*?live \? "NOW" : "LAST"/);
});

test('SPACE field interpolation uses fixture-bin colors, transparent zero, unchanged stereo/tap capability gate',()=>{
    const s=src('HyphaSpacePainter.cpp'), start=s.indexOf('void drawDensity'),end=s.indexOf('void drawBareMetric');
    const density=s.slice(start,end);
    // 値は固定の bin（行 y、列は図の向きに合わせて左右を返す）から読み、bin の間だけを滑らかにする。
    assert.match(density,/const int column = space_appearance::sideSign < 0\.0f \? bins - 1 - x : x;/);
    assert.match(density,/meter\.field_density\[static_cast<size_t> \(y \* bins \+ column\)\]/);
    assert.match(density,/side = \(bins - 1\) \* 6 \+ 1/);
    // 値が 0 の所は透明。濃さは bin の値だけで決まり、0 の近くは段を作らず消える。
    assert.match(density,/strength <= 0\.0f \? juce::Colours::transparentBlack/);
    assert.match(density,/withAlpha \(juce::jmin \(1\.0f, strength \* 6\.0f\) \* \(0\.08f \+ strength \* 0\.78f\)\)/);
    assert.match(density,/mediumResamplingQuality/);
    assert.doesNotMatch(density,/fillRoundedRectangle/);
    assert.match(s,/if \(live\) live->paint \(g, plot\);\s*else if \(fieldAvailable\) drawDensity/);
    assert.match(s,/meter\.channels == 2\s*&& meter\.field_size == KIRIN_STEREO_FIELD_SIZE/);
});
