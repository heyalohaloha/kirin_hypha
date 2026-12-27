namespace hypha::tests
{
struct PlayingField { using Type = std::atomic<bool> KirinHyphaProcessorBase::*; friend Type fixturePlaying (PlayingField); };
template <class Tag, typename Tag::Type Member> struct PlayingAccess
{ friend typename Tag::Type fixturePlaying (Tag) { return Member; } };
template struct PlayingAccess<PlayingField, &KirinHyphaProcessorBase::lastPlaying>;
struct EnableHeadlessWrites { using Type = void (KirinHyphaProcessorBase::*) (); friend Type fixturePlaying (EnableHeadlessWrites); };
template struct PlayingAccess<EnableHeadlessWrites, &KirinHyphaProcessorBase::enableWritesNow>;
struct FormatHandleLock { using Type = juce::CriticalSection KirinHyphaProcessorBase::*; friend Type fixturePlaying (FormatHandleLock); };
template struct PlayingAccess<FormatHandleLock, &KirinHyphaProcessorBase::handleLock>;
struct LiveField { using Type = hypha::live_compare::ProcessorState KirinHyphaProcessorBase::*; friend Type fixtureLive (LiveField); };
template <class Tag, typename Tag::Type Member> struct LiveAccess
{ friend typename Tag::Type fixtureLive (Tag) { return Member; } };
template struct LiveAccess<LiveField, &KirinHyphaProcessorBase::liveCompare>;
struct BlindField { using Type = hypha::local_blind::LocalBlindProductSession KirinHyphaProcessorBase::*; friend Type fixtureBlind (BlindField); };
template <class Tag, typename Tag::Type Member> struct BlindAccess
{ friend typename Tag::Type fixtureBlind (Tag) { return Member; } };
template struct BlindAccess<BlindField, &KirinHyphaProcessorBase::localBlindProductSession>;
struct MenuField { using Type = void (KirinHyphaEditor::*) (int, const juce::Array<KirinHyphaProcessorBase::PreCandidate>&); friend Type fixtureMenu (MenuField); };
template <class Tag, typename Tag::Type Member> struct MenuAccess
{ friend typename Tag::Type fixtureMenu (Tag) { return Member; } };
template struct MenuAccess<MenuField, &KirinHyphaEditor::handleCandidateMenu>;
struct PreviewField { using Type = KirinPairPreviewValue KirinHyphaEditor::*; friend Type fixturePreview (PreviewField); };
template <class Tag, typename Tag::Type Member> struct PreviewAccess
{ friend typename Tag::Type fixturePreview (Tag) { return Member; } };
template struct PreviewAccess<PreviewField, &KirinHyphaEditor::pairPreviewShown>;
struct NoticeField { using Type = bool KirinHyphaEditor::*; friend Type fixtureNotice (NoticeField); };
template <class Tag, typename Tag::Type Member> struct NoticeAccess
{ friend typename Tag::Type fixtureNotice (Tag) { return Member; } };
template struct NoticeAccess<NoticeField, &KirinHyphaEditor::automaticPairNotice>;
struct NameField { using Type = hypha::EditableName KirinHyphaEditor::*; friend Type fixtureName (NameField); };
template <class Tag, typename Tag::Type Member> struct NameAccess
{ friend typename Tag::Type fixtureName (Tag) { return Member; } };
template struct NameAccess<NameField, &KirinHyphaEditor::nameField>;
struct ToastField { using Type = juce::String KirinHyphaEditor::*; friend Type fixtureToast (ToastField); };
template <class Tag, typename Tag::Type Member> struct ToastAccess
{ friend typename Tag::Type fixtureToast (Tag) { return Member; } };
template struct ToastAccess<ToastField, &KirinHyphaEditor::toastText>;
struct SelectField { using Type = void (KirinHyphaEditor::*)(); friend Type fixtureSelect (SelectField); };
template <class Tag, typename Tag::Type Member> struct SelectAccess
{ friend typename Tag::Type fixtureSelect (Tag) { return Member; } };
template struct SelectAccess<SelectField, &KirinHyphaEditor::selectPairPreview>;
}
