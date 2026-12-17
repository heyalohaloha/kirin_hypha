// KirinHyphaEditor class scope. This lifetime owns the transient; processors do not save it.
hypha::watch::ViewCodes readWatchView (bool& blind);
hypha::watch::RequestGuards watchRequestGuards (std::uint32_t now);
void noteWatchLocalAction() noexcept;
void clearWatchTransient (bool localUser);
void retireHiddenWatchView (bool explicitVisibility);
void chooseWatchTimeRange (hypha::observatory::TimeRange);
void paintWatchTransient (hypha::watch::ViewCodes, std::uint8_t storedRange);
void guardWatchTransient();
void serviceWatchRequest();
void addWatchRequestMenu (juce::PopupMenu&);
bool handleWatchRequestMenu (int);
hypha::watch::TransientView watchTransient;
