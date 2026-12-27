// KirinHyphaProcessorBase class-scope declarations, editor message thread only.
// Observatory の窓の大きさ・領域・対象・時間幅・MEASURE の表示モードの保存値の口。
// PluginProcessor.h の行数を 500 行以下に保つため、ここへ分けた（宣言の中身は同じ）。
uint32_t observatoryEditorSizePreference() const
{
    return preferredEditorSize.load (std::memory_order_acquire);
}
bool setObservatoryEditorSizePreference (int width, int height);
void notifyObservatoryEditorSizeChanged();
uint8_t observatoryDomainPreference() const
{
    return preferredObservatoryDomain.load (std::memory_order_acquire);
}
uint8_t observatoryTargetPreference() const
{
    return preferredObservatoryTarget.load (std::memory_order_acquire);
}
uint8_t observatoryTimeRangePreference() const
{
    return preferredObservatoryTimeRange.load (std::memory_order_acquire);
}
// LEVEL の数字と図の割合。-1 は値を持たない新しい挿し込み（利用者が最後に選んだ形を使う）。
// project を開いた時は project の値（無ければ初めの形）。
int levelSplitPreference()
{
    int none = -1;
    if (preferredLevelSplit.load (std::memory_order_acquire) < 0)
        preferredLevelSplit.compare_exchange_strong (none, hypha::level_split::rememberedPosition(),
                                                     std::memory_order_acq_rel);
    return preferredLevelSplit.load (std::memory_order_acquire);
}
// DAW が状態を復元した回数。取っ手を引いている最中の復元を見分ける。
uint32_t levelSplitRestoreCount() const noexcept { return levelSplitRestores.load (std::memory_order_acquire); }
void setLevelSplitPreference (int position)
{
    position = hypha::level_split::clamped (position);
    hypha::level_split::rememberPosition (position);
    if (preferredLevelSplit.exchange (position, std::memory_order_acq_rel) != position)
        updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
}
void setObservatoryDomainPreference (uint8_t value);
void setObservatoryTargetPreference (uint8_t value);
void setObservatoryTimeRangePreference (uint8_t value);
uint8_t measureModePreference() const noexcept { return preferredMeasureMode.load (std::memory_order_acquire); }
void setMeasureModePreference (uint8_t mode);
uint8_t autoPlanPreference() const noexcept { return preferredAutoPlan.load (std::memory_order_acquire); }
void setAutoPlanPreference (uint8_t plan)
{
    // The offer on screen was prepared for the other list.
    if (role != Role::Post || plan > 1u || preferredAutoPlan.exchange (plan, std::memory_order_acq_rel) == plan) return;
    signalMeasureCallback.invalidateForNativeRelease (SignalEnd::planChanged);
    updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
}
