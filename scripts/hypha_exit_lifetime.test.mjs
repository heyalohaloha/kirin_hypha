// The host unloads Hypha's DLL after its graphics threads are gone. A picture, typeface or font kept for
// the module's lifetime is destroyed there, and Windows hosts crash as they quit (Pro Tools, 2026-12-23).
// Such objects belong in HyphaKeptArt.h, which JUCE empties beforehand. An object that owns a thread
// belongs in HyphaModuleOwned.h: its lock may never be released again once Windows has stopped the thread.
import assert from 'node:assert/strict';
import { readdirSync, readFileSync } from 'node:fs';
import { join, relative } from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('../juce_shell/src/', import.meta.url));
const graphicType = String.raw`(?:juce::)?(?:Image|Typeface(?:::Ptr)?|Font|Drawable\w*|TextLayout|GlyphArrangement|AttributedString|LookAndFeel\w*|\w+LookAndFeel)`;
const graphic = new RegExp(String.raw`(?<![\w:])${graphicType}(?!\w)|\bMetricChassisPair\b|\bPaintMemo\b`);
// Only text or a yes/no comes out of these: no graphics object outlives the call.
const plain = [
  /static const auto family = \[\][\s\S]*?getDefaultSansSerifFontName\(\);\s*\}\(\);/g,
  /static const auto \w+ = juce::Font::findAllTypefaceStyles \([^)]*\)\.contains \([^)]*\);/g,
];
// Menu styles (the shared one, its opaque twin and the app picker): colours and drawing code, no picture or font member (checked below).
const styles = new Map([
  ['HyphaKirinPopupMenu.h', ['static LookAndFeel lookAndFeel;', 'static LookAndFeel lookAndFeel (true);']],
  ['app_compare/AppPickerLookAndFeel.h', ['static AppPickerLookAndFeel look;']],
]);

const withoutComments = (source) => source.replace(/\/\*[\s\S]*?\*\//g, '').replace(/\/\/[^\n]*/g, '');

function closing(text, open) {
  let depth = 0;
  for (let i = open; i < text.length; ++i) {
    if ('({['.includes(text[i])) ++depth;
    else if (')}]'.includes(text[i]) && --depth === 0) return i;
  }
  return -1;
}

function definition(text, from) {
  let depth = 0;
  for (let i = from; i < text.length; ++i) {
    const c = text[i];
    if ('({['.includes(c)) ++depth;
    else if (')}]'.includes(c)) { if (--depth < 0) return null; }
    else if (c === ';' && depth === 0) return text.slice(from, i + 1);
  }
  return null;
}

// "Type name (Parameter p)" declares a function; "Type name (14.0f)" makes an object.
function declaresFunction(body) {
  const call = body.match(/^(?:(?:static|thread_local|inline|const)\s+)*[\w:<>,\s*&]+?[\s*&]\w+\s*\(/);
  if (!call || /=/.test(call[0])) return false;
  const end = closing(body, call[0].length - 1);
  const inside = body.slice(call[0].length, end).trim();
  if (inside === '') return true;
  return !/^(?:[-\d."'({[]|[a-z_]\w*\s*(?:$|[,.(+*/-])|[\w:]+\s*[({])/.test(inside)
    || /^(?:int|float|double|bool|char|auto|unsigned|size_t|void)\b/.test(inside);
}

// Text outside every function, class and initialiser: only what a namespace holds.
function namespaceLevel(text) {
  let out = '';
  for (let i = 0; i < text.length; ++i) {
    if (text[i] !== '{') { out += text[i]; continue; }
    if (/(?:\bnamespace(?:\s+[\w:]+)?|extern\s+"C")\s*$/.test(out)) { out += ';'; continue; }
    const end = closing(text, i);
    if (end < 0) return out;
    out += '{}';
    if (/\)\s*(?:const|noexcept|override|\s)*\{\}$/.test(out)) out += ';'; // a function's body ends it
    i = end;
  }
  return out.replace(/\}/g, (c, at) => (out[at - 1] === '{' ? c : ';'));
}

// Local structs that hold a graphics object are graphics objects too.
function holders(text) {
  const names = [];
  for (const match of text.matchAll(/\b(?:struct|class)\s+(\w+)(?:\s+final)?\s*(?::[^{;]*)?\{/g)) {
    const inside = text.slice(match.index + match[0].length, closing(text, match.index + match[0].length - 1));
    const member = new RegExp(String.raw`(?:^|[;{}:])\s*(?:const\s+|mutable\s+)*(?:${graphicType}|std::(?:unique_ptr|shared_ptr|optional|array|vector)<[^;]*?${graphicType}[^;]*?>)\s+\w+\s*(?:;|=|\{|,)`);
    if (member.test(inside)) names.push(match[1]);
  }
  return names;
}

export function graphicFunctions(source) {
  const made = new RegExp(String.raw`(?<![\w:])(?:const\s+)?${graphicType}\s*[&*]?\s*(\w+)\s*\([^;{]*\)\s*(?:const\s*)?(?:noexcept\s*)?[;{]`, 'g');
  return [...withoutComments(source).matchAll(made)].map((m) => m[1]);
}

export function moduleLifetimeGraphics(file, source, makers = new Set(graphicFunctions(source))) {
  let text = withoutComments(source);
  for (const allowed of plain) text = text.replace(allowed, '');
  for (const style of styles.get(file) ?? []) text = text.replace(style, '');
  const held = holders(text);
  const holder = held.length ? new RegExp(String.raw`\b(?:${held.join('|')})\b`) : null;
  const found = [];
  const judge = (body) => {
    if (declaresFunction(body)) return;
    const type = body.split(/[={(]/)[0];
    const made = body.match(/\bauto\b[^=]*=\s*(?:[\w:]+::)?(\w+)\s*\([^;]*\)\s*;$/);
    if (graphic.test(body) || holder?.test(type) || (made && makers.has(made[1])))
      found.push(body.replace(/\s+/g, ' ').slice(0, 120));
  };
  for (const match of text.matchAll(/(?<![\w:])(?:static|thread_local)(?![\w])\s+(?!constexpr|inline\s+constexpr)/g)) {
    if (/\b(?:static|thread_local)\s+$/.test(text.slice(0, match.index))) continue; // "static thread_local" once
    const body = definition(text, match.index);
    if (body) judge(body);
  }
  const direct = new RegExp(String.raw`^(?:const\s+|inline\s+)*(?:${graphicType}|std::\w+<[^;]*${graphicType}[^;]*>)\s+\w+\s*(?:$|=|\{|\()`);
  for (const statement of namespaceLevel(text.replace(/^\s*#.*$/gm, '')).split(';')) {
    const body = statement.trim();
    if (direct.test(body)) judge(`${body};`);
  }
  return found;
}

export function bareThreadOwners(source, owners) {
  const text = withoutComments(source);
  const found = [];
  for (const match of text.matchAll(/(?<![\w:])static\s+((?:std::\w+<)*(?:[\w:]+::)?(\w+)>*)\s+\w+\s*(?:;|\{|=)/g))
    // A static weak_ptr owns nothing: it never runs the destructor, at detach or at exit.
    if (owners.has(match[2]) && ! /^static\s+std::weak_ptr</.test(match[0])) found.push(match[0]);
  return found;
}

// The class whose member list names the thread.
export function threadOwners(source) {
  const text = withoutComments(source);
  const names = [];
  for (const match of text.matchAll(/\b(?:struct|class)\s+(\w+)(?:\s+final)?\s*(?::[^{;]*)?\{/g)) {
    const inside = text.slice(match.index + match[0].length, closing(text, match.index + match[0].length - 1));
    if (/(?:^|[;}:])\s*std::(?:thread|jthread|(?:array|vector)<std::j?thread[^;]*>)\s+\w+/.test(inside)) names.push(match[1]);
  }
  return names;
}

function sources(directory) {
  return readdirSync(directory, { withFileTypes: true }).flatMap((entry) => {
    const path = join(directory, entry.name);
    return entry.isDirectory() ? sources(path) : /\.(?:cpp|h|mm|inc)$/.test(entry.name) ? [path] : [];
  });
}
const files = sources(root).map((path) => [relative(root, path).replaceAll('\\', '/'), readFileSync(path, 'utf8')]);

test('no picture, typeface or font lives as long as the module', () => {
  assert.ok(files.length > 300, `only ${files.length} sources read`);
  const makers = new Set(files.flatMap(([, source]) => graphicFunctions(source)));
  assert.ok(makers.has('installedKimeraTypeface') || makers.size > 20, `only ${makers.size} makers read`);
  assert.deepEqual(files.flatMap(([file, source]) =>
    moduleLifetimeGraphics(file, source, makers).map((what) => `${file}: ${what}`)), []);
});

test('the guard sees every form that a host would destroy at detach', () => {
  for (const bad of [
    'const juce::Image& a() { static const juce::Image shared = juce::ImageFileFormat::loadFrom (d, n); return shared; }',
    'const juce::Image& b() { static const auto image = [] { juce::Image i; return i; }(); return image; }',
    'auto c() { static const std::array<juce::Image, 4> v = make(); return v; }',
    'auto d() { static const auto t = juce::Typeface::createSystemTypefaceFor (d, n); return t; }',
    'float e() { thread_local PaintMemo<std::tuple<juce::String, juce::Font>, float, 4> m; return m.get(); }',
    'auto f() { static const auto a = std::make_shared<const MetricChassisPair> (MetricChassisPair {}); return a; }',
    'auto& g() { static AppPickerLookAndFeel look; return look; }',
    'float h() { static juce::Font f (14.0f); return f.getHeight(); }',
    'juce::Typeface::Ptr face() { return {}; } auto i() { static const auto saved = face(); return saved; }',
    'void j() { struct Entry { float scale = 0; juce::Image artwork; }; static std::array<Entry, 2> cache; use (cache); }',
    'void k() { struct Layer { std::vector<int> cells; juce::Image image; }; static thread_local Layer last; use (last); }',
    'namespace { juce::Font f { 14.0f }; }',
    'namespace a::b { int n() { return 1; } const juce::Image kept; }',
  ]) assert.equal(moduleLifetimeGraphics('x.cpp', bad).length, 1, bad);
  for (const good of [
    'static juce::Image makeImage (juce::Point<int> size, float scale) { return {}; }',
    'static juce::Font font (Context context) { return labelFont (context); }',
    'static PairMenuLookAndFeel& pairMenuLookAndFeel();',
    'static juce::Image picture (int);',
    'static constexpr int width = 4;',
    'static const auto stop = juce::String::fromUTF8 (u8"x");',
    'namespace n { juce::Font labelFont (Context c) { juce::Font f { 14.0f }; return f; } class Row { juce::Font font; }; }',
    'void a() { struct Entry { juce::Image artwork; }; Entry entry; static int tick = 0; }',
  ]) assert.deepEqual(moduleLifetimeGraphics('x.cpp', good), [], good);
});

test('a module-lifetime object that owns a thread leaves it alone when the process ends', () => {
  const owners = new Set(files.flatMap(([, source]) => threadOwners(source)));
  assert.ok(owners.has('DevicePagePreparation') && owners.has('Service') && owners.has('ProductPair'), [...owners].join(' '));
  owners.add('ProductSignalRegistry'); // holds the ProductPair objects
  assert.deepEqual(files.flatMap(([file, source]) => {
    // Type name Queue also exists in stopped_evidence, but it is exactly a fixed
    // array and atomics consumed by an existing worker, not ui_write::Queue.
    if (file === 'signal/ProductStoppedEvidence.h') {
      const shape = source.match(/struct Queue\s*\{([\s\S]*?)\n\};/);
      assert.ok(shape);
      assert.match(shape[1],/^\s*std::array<Record,64> rows \{\};\s*std::atomic<std::uint32_t> write \{\}, read \{\};\s*std::atomic<bool> overflow \{\};\s*std::atomic_flag draining = ATOMIC_FLAG_INIT;\s*$/);
      assert.deepEqual(threadOwners(source), []);
      return bareThreadOwners(source.replace('static Queue value;', ''), owners).map(what => `${file}: ${what}`);
    }
    return bareThreadOwners(source, owners).map(what => `${file}: ${what}`);
  }), []);
  assert.equal(bareThreadOwners('Service& s() { static Service instance; return instance; }', owners).length, 1);
  assert.equal(bareThreadOwners('static std::vector<std::shared_ptr<DevicePagePreparation>> pool;', owners).length, 1);
  assert.equal(bareThreadOwners('static std::shared_ptr<DevicePagePreparation> kept;', owners).length, 1);
  assert.equal(bareThreadOwners('static std::weak_ptr<DevicePagePreparation> only;', owners).length, 0);
  const held = files.filter(([file]) => file !== 'HyphaModuleOwned.h').map(([, s]) => s).join('\n').match(/static ModuleOwned</g);
  assert.equal(held?.length, 5); // H758 adds ui_write::Queue
  const owned = readFileSync(join(root, 'HyphaModuleOwned.h'), 'utf8');
  assert.match(owned, /~ModuleOwned\(\) \{ if \(processIsEnding\(\)\) \(void\) object\.release\(\); \}/);
});

test('the shared menu style keeps no picture or font of its own', () => {
  const style = readFileSync(join(root, 'HyphaTextLookAndFeel.h'), 'utf8');
  assert.doesNotMatch(style, /^\s*(?:mutable\s+)?(?:juce::)?(?:Image|Font|Typeface::Ptr|std::unique_ptr<[^>]*>)\s+\w+\s*(?:;|\{|=)/m);
});

test('the store is emptied by JUCE and its keys are used once each', () => {
  const store = readFileSync(join(root, 'HyphaKeptArt.h'), 'utf8');
  assert.match(store, /class Store final : private juce::DeletedAtShutdown/);
  const items = store.match(/enum class Item\s*\{([\s\S]*?)\}/)[1].split(',').map((x) => x.trim()).filter(Boolean);
  const all = files.filter(([file]) => file !== 'HyphaKeptArt.h').map(([, source]) => source).join('\n');
  for (const item of items) {
    const uses = all.match(new RegExp(`kept_art::Item::${item}\\b`, 'g'))?.length ?? 0;
    assert.equal(uses, item === 'mycelium' ? 2 : 1, item);
  }
});
