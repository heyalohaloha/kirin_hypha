#include "measure/MeasureLayout.h"
#include "HyphaTextStyle.h"
#include "HyphaTextLookAndFeel.h"
#include <iostream>

using namespace hypha;
namespace {
bool illegalStart(juce::juce_wchar c) {
    return juce::String::fromUTF8(u8"、。，．・：；？！ー」』）】〕〉》…‥ぁぃぅぇぉっゃゅょゎァィゥェォッャュョヮヵヶ゙゚").containsChar(c)
        || juce::String(",.)]!?:;").containsChar(c);
}
bool illegalEnd(juce::juce_wchar c) {
    return juce::String::fromUTF8(u8"「『（【〔〈《").containsChar(c)||c=='('||c=='[';
}
using Layout=measure_face::MeasureLayout;
const char* allStop[] = {"BLOCKED HOST","BLOCKED REAPER AU DEVICE SOURCE","BLOCKED BUFFER SOURCE",
  "BLOCKED STUDIO PRO DEVICE BUFFER","BLOCKED CUBASE DEVICE BUFFER","BLOCKED CUBASE GEOMETRY ONLY",
  "BLOCKED AAX PLAYBACK ENGINE","BLOCKED AAX MAC OUTPUT BUFFER","BLOCKED AAX NO RECENT PROCESSING",
  "BLOCKED OS","BLOCKED AU SEPARATE PROCESS","BLOCKED ADMISSION","BLOCKED POST","BLOCKED MODE",
  "BLOCKED CONTROL","BLOCKED PLAN INCOMPLETE SINE CYCLE","BLOCKED PLAN LEVEL DURATION GRID",
  "BLOCKED CUBASE READING PAIR","BLOCKED STUDIO NO RECENT PROCESSING","BLOCKED STUDIO PRO DEVICE BUFFER HAL ONLY",
  "BLOCKED AAX TRANSPORT UNCONFIRMED","BLOCKED VST CALLBACK SIZE CHANGING"};
}
int main(int argc,char**argv) {
    if (argc!=2) return 4;
    int violations=0, linesCount=0;
    const auto out=juce::File(argv[1]);
    if (out.createDirectory().failed()) return 5;
    juce::ScopedJuceInitialiser_GUI init;
    const auto cases={juce::String::fromUTF8(u8"停止中の音声経路を確認できません。測定トラックのPREとPOSTを確認してください。"),
        juce::String::fromUTF8(u8"ドライバーのバッファを確認してください。"),
        juce::String::fromUTF8(u8"（「PRE / POST の確認」、音の測定を開始します。）（確認してください。）"),
        juce::String::fromUTF8(u8"項目（ＡＢＣＤＥＦＧＨＩＪＫＬＭ）を確認してください。"),
        juce::String::fromUTF8(u8"パラメーターを読み取れませんでした。比較を取り消してください。"),
        juce::String::fromUTF8(u8"経路を確認してください。まっすぐ入力してください。")};
    auto check=[&](const juce::String& label,const juce::StringArray& lines,int width) {
        for (const auto& text:lines) {
            const auto line = text.trim();
            if (line.isEmpty()) continue;
            ++linesCount;
            if (illegalStart(line[0]) || illegalEnd(line.getLastCharacter())) {
                std::cerr << width << '\t' << label << '\t' << line << '\n'; ++violations;
            }
        }
    };
    for(auto panel:{300,375,600,900}) for (auto lang : {i18n::Language::japanese,i18n::Language::english}) {
        const auto c=presentation::forEditor(panel,350);
        const auto ja=lang==i18n::Language::japanese;
        const i18n::ScopedLanguage language(lang);
        const auto f=nativeTextFontLike(monoFont(c,typography::TextRole::status));
        juce::Image image(juce::Image::RGB,panel,52+132*static_cast<int>(std::size(allStop)),true);
        juce::Graphics g(image);
        g.fillAll(juce::Colour(0xff181312));
        g.setColour(juce::Colours::white);
        g.setFont(labelFont(f,f.getHeight()));
        int y=36;
        for(const auto* status:allStop) {
            const auto body=i18n::tr(Layout::blockText(status));
            const auto compact=i18n::tr(Layout::compactBlockText(status));
            const juce::Rectangle<int> card{12,y,panel-24,128};
            g.setColour(juce::Colour(0xff2c2122));g.fillRoundedRectangle(card.toFloat(),4.f);
            g.setColour(juce::Colour(0xfff6d4a9));
            text_style::drawLines(g,compact,card.reduced(7).withHeight(26),juce::Justification::topLeft,2,text_style::LabelPolicy::fixed);
            g.setColour(juce::Colours::white);
            text_style::ShownTextLog lines;
            text_style::drawLines(g,body,card.reduced(7).withTrimmedTop(26),juce::Justification::topLeft,6,text_style::LabelPolicy::fixed);
            if(ja){
                if (!requiresJapaneseGlyphs(body) || lines.texts().isEmpty()
                    || lines.areas().back().getBottom() > card.getBottom() - 7.f) {
                    std::cerr << "Missing Japanese catalog/paint for " << status << ": " << body << '\n'; return 7;
                }
                check(status,lines.texts(),panel-38);
            }
            y+=132;
        }
        auto png=out.getChildFile("kin-"+juce::String(panel)+(ja?"-ja.png":"-en.png"));
        if (png.existsAsFile()) return 12; // require a fresh evidence directory
        juce::FileOutputStream sink(png);
        if (!sink.openedOk()||!juce::PNGImageFormat().writeImageToStream(image,sink)) return 6;
    }
    const auto c=presentation::forEditor(300,350);
    const auto f=nativeTextFontLike(monoFont(c,typography::TextRole::status));
    for(const auto& s:cases) for(int w=24;w<=300;++w) {
        const auto broken=text_style::japaneseLines(s,f,float(w));
        check(s,broken,w);
        if (broken.joinIntoString("").removeCharacters(" ") != s.removeCharacters(" ")) return 8;
        if (w>=100)
            for (const auto& line:broken)
                if (f.getStringWidthFloat(line)>float(w)+0.01f) return 9;
    }
    std::cout<<"Lines "<<linesCount<<" ; illegal "<<violations<<'\n'; return violations!=0;
}
