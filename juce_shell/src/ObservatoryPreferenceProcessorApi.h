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
void setObservatoryDomainPreference (uint8_t value);
void setObservatoryTargetPreference (uint8_t value);
void setObservatoryTimeRangePreference (uint8_t value);
uint8_t measureModePreference() const noexcept { return preferredMeasureMode.load (std::memory_order_acquire); }
void setMeasureModePreference (uint8_t mode);
