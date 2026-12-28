    struct ResultSurface final : juce::Component
    {
        explicit ResultSurface (View& v) : owner (v)
        {
            setComponentID ("measure-auto-inventory");
            setWantsKeyboardFocus (true);
            setMouseClickGrabsKeyboardFocus (false);
            setExplicitFocusOrder (13); // after the existing Observatory header
        }
        int cursor {};
        int lastPage = -1;
        bool lastActionable = false;
        int rowCount() const
        {
            const auto body = layout();
            if (! owner.autoPresented() || ! body.drawsInventory()) return 0;
            const int first = owner.measurement.page * body.pageSize();
            return juce::jlimit (0, body.pageSize(), int (owner.measurement.automatic.rows.size()) - first);
        }
        const measure_face::InventoryEntry* current() const
        {
            if (cursor < 0 || cursor >= rowCount()) return nullptr;
            const auto index = owner.measurement.page * layout().pageSize() + cursor;
            return &owner.measurement.automatic.rows[std::size_t (index)];
        }
        bool rowActionable() const
        {
            const auto* row = current();
            return row != nullptr && row->reading.isNotEmpty()
                && owner.measurement.automatic.lookup (row->origin) != nullptr;
        }
        void updateAccessibilityRole()
        {
            // A view switch may be initiated by the current AX press itself.
            // Rebuild only while the inventory is visible, not during its retirement.
            if (! isVisible()) return;
            const bool actionable = rowActionable();
            if (lastActionable != actionable)
            {
                lastActionable = actionable;
                invalidateAccessibilityHandler();
            }
        }
        auto currentItemName() const
        {
            const auto& view = owner.measurement;
            const auto& a = view.automatic;
            using SessionStage = measure_face::SessionStage;
            const bool itemBody = owner.autoPresented() && view.active()
                && ! view.autoBodyIncomplete && view.nextStartReason.isEmpty()
                && ! a.status.startsWith ("BLOCKED ") && ! a.hasInterruptedResults()
                && (a.stage == SessionStage::measuring || a.stage == SessionStage::refining
                    || a.stage == SessionStage::history);
            const auto item = view.currentAutoItem.visibleDuringBody (itemBody, a.run);
            return item ? juce::String::fromUTF8 (i18n::current() == i18n::Language::japanese
                ? item->name->ja : item->name->en) : juce::String {};
        }
        void updateKeyboardSurface()
        {
            const bool changedPage = lastPage != owner.measurement.page;
            if (changedPage) { cursor = 0; lastPage = owner.measurement.page; }
            const auto count = rowCount();
            cursor = juce::jlimit (0, juce::jmax (0, count - 1), cursor);
            setWantsKeyboardFocus (count > 0 || currentItemName().isNotEmpty());
            updateAccessibilityRole();
            if (count == 0 && currentItemName().isEmpty() && hasKeyboardFocus (false)
                && owner.measureAuto.isShowing() && owner.measureAuto.isEnabled() && owner.measureAuto.getPeer() != nullptr)
                owner.measureAuto.grabKeyboardFocus();
            if (changedPage && count > 0)
                if (auto* handler = getAccessibilityHandler())
                {
                    handler->notifyAccessibilityEvent (juce::AccessibilityEvent::titleChanged);
                    handler->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
                }
        }
        bool presentsReading (const measure_face::InventoryEntry& row) const
        {
            return row.presentsReading (owner.measurement.automatic.lookup (row.origin) != nullptr);
        }
        bool activateCurrent()
        {
            const auto* row = current();
            if (! isVisible() || ! isEnabled() || row == nullptr || row->reading.isEmpty()
                || ! owner.measurement.automatic.lookup (row->origin))
            {
                owner.changedMeasureChoice();
                return false;
            }
            const bool keyboard = hasKeyboardFocus (false);
            const bool selected = owner.selectResult (row->origin); // UI selection only, never Start
            if (selected && keyboard && owner.measureSignal.isShowing()
                && owner.measureSignal.isEnabled() && owner.measureSignal.getPeer() != nullptr)
                owner.measureSignal.grabKeyboardFocus();
            return selected;
        }
        bool keyPressed (const juce::KeyPress& key) override
        {
            const auto code = key.getKeyCode();
            const auto count = rowCount();
            if (count == 0 || key.getModifiers().isAnyModifierKeyDown()) return false;
            if (code == juce::KeyPress::returnKey || code == juce::KeyPress::spaceKey)
                return activateCurrent();
            if (code != juce::KeyPress::upKey && code != juce::KeyPress::downKey) return false;
            const auto next = juce::jlimit (0, count - 1, cursor + (code == juce::KeyPress::upKey ? -1 : 1));
            if (next == cursor) return true;
            cursor = next;
            updateAccessibilityRole();
            if (auto* handler = getAccessibilityHandler())
            {
                handler->notifyAccessibilityEvent (juce::AccessibilityEvent::titleChanged);
                handler->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
            }
            repaint();
            return true;
        }
        void focusGained (FocusChangeType) override { repaint(); }
        void focusLost (FocusChangeType) override { repaint(); }
        std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
        {
            class Reading final : public juce::AccessibilityTextValueInterface
            {
            public:
                explicit Reading (ResultSurface& s) : surface (s) {}
                bool isReadOnly() const override { return true; }
                juce::String getCurrentValueAsString() const override
                {
                    if (const auto* row = surface.current())
                        return ! surface.presentsReading (*row)
                            ? i18n::tr ("No measured value")
                            : text_style::shownText (row->reading);
                    return {};
                }
                void setValueAsString (const juce::String&) override {}
            private:
                ResultSurface& surface;
            };
            class Handler final : public juce::AccessibilityHandler
            {
            public:
                Handler (ResultSurface& c, juce::AccessibilityActions actions)
                    : AccessibilityHandler (c, c.rowActionable() ? juce::AccessibilityRole::button
                                                               : juce::AccessibilityRole::staticText, std::move (actions),
                          Interfaces { std::make_unique<Reading> (c), nullptr, nullptr, nullptr }), surface (c) {}
                juce::String getTitle() const override
                {
                    const auto heading = japanese() ? juce::String::fromUTF8 (u8"AUTO測定結果") : juce::String ("AUTO results");
                    const auto* row = surface.current();
                    if (row) return heading + ": " + text_style::shownText (spoken (row->title));
                    const auto currentItem = surface.currentItemName();
                    return currentItem.isEmpty() ? heading : i18n::tr ("Currently measuring:") + " " + currentItem;
                }
                juce::String getDescription() const override
                {
                    const auto* row = surface.current();
                    const auto currentItem = surface.currentItemName();
                    const auto progress = currentItem.isEmpty() ? juce::String {}
                        : i18n::tr ("Currently measuring:") + " " + currentItem + ". ";
                    if (! row) return progress.isEmpty() ? progress : progress + i18n::tr ("This item is read-only.");
                    const auto none = i18n::tr ("No measured value");
                    const bool selectable = surface.rowActionable();
                    const auto keys = i18n::tr (selectable ? "Use Up and Down. Return opens the details."
                                                              : "Use Up and Down. This row is read-only.");
                    const auto* measured = surface.owner.measurement.automatic.lookup (row->origin);
                    const auto scope = measured && row->title != "STEREO"
                        ? juce::String(measure_face::measuredChannel(measured->selection.recipeCode,measured->selection.measuredChannels))
                        : row->measuredChannel;
                    const auto spokenScope = surface.presentsReading(*row) && scope.isNotEmpty()
                        ? ". " + text_style::shownText(i18n::tr(scope)) : juce::String();
                    const auto state = row->state.trim();
                    const auto spokenState = state.isEmpty() || state == "-" || state == "---" || state == juce::String::fromUTF8 (u8"—")
                        ? i18n::tr (surface.presentsReading (*row) ? "Measurement status unavailable" : "No measured value")
                        : text_style::shownText (state.startsWith ("No signal") ? i18n::tr (state) : state);
                    return progress + (! surface.presentsReading (*row) ? none : text_style::shownText (row->reading))
                        + spokenScope + ". " + spokenState + ". " + keys;
                }
            private:
                static bool japanese() { return i18n::current() == i18n::Language::japanese; }
                // Japanese readers hear the same family names the card shows (not the English keys).
                static juce::String spoken (const juce::String& name)
                {
                    if (! japanese()) return name;
                    const char* jp[] = { u8"遅延", u8"振幅", u8"ダイナミクス", u8"歪み", u8"ステレオ", u8"ラウドネス" };
                    for (int i = 0; i < 6; ++i)
                        if (name == measure_face::MeasureLayout::inventoryTitle (i)) return juce::String::fromUTF8 (jp[i]);
                    return name;
                }
                ResultSurface& surface;
            };
            auto actions = juce::AccessibilityActions();
            if (rowActionable())
                actions.addAction (juce::AccessibilityActionType::press, [this] {
                    // AX actions are deliberately not deferred across a new AUTO revision.
                    if (auto* thread = juce::MessageManager::getInstanceWithoutCreating();
                        thread && thread->isThisTheMessageThread()) activateCurrent();
                });
            return std::make_unique<Handler> (*this, std::move (actions));
        }
        View& owner;
        std::optional<measure_face::PointId> down;
        std::uint64_t revision {};
        measure_face::MeasureLayout layout() const
        {
            return measure_face::MeasureLayout (getBounds()).inventory (owner.measurement.automatic.rows.size());
        }
        void updateTerrainHover (std::optional<measure_face::Dot> pointer)
        {
            const auto body = layout();
            const auto before = owner.measurement.terrainHoverPoint (body);
            owner.measurement.terrainHover = pointer;
            if (! (before == owner.measurement.terrainHoverPoint (body))) repaint();
        }
        void mouseEnter (const juce::MouseEvent& e) override { mouseMove (e); }
        void mouseMove (const juce::MouseEvent& e) override
        {
            updateTerrainHover (e.getEventRelativeTo (&owner).position);
            setMouseCursor (locate (e) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        }
        void mouseExit (const juce::MouseEvent&) override { updateTerrainHover ({}); }
        void visibilityChanged() override
        {
            if (! isVisible()) updateTerrainHover ({});
        }
        void paint (juce::Graphics& g) override
        {
            // An independent overlay; never changes hit targets or plot pixels.
            const juce::Graphics::ScopedSaveState restore (g);
            g.setOrigin (-getX(), -getY());
            owner.measurement.paintTerrainHover (g, layout());
            paintOpenMarks (g);
            if (hasKeyboardFocus (false) && current() != nullptr)
            {
                g.setColour (juce::Colour (0xfff5d490));
                g.drawRect (layout().row (cursor, rowCount()).reduced (1), 2);
            }
        }
        // Only a card that opens its measurement carries the arrow; one without a
        // value or without a plan to open shows none, so it never looks pressable.
        void paintOpenMarks (juce::Graphics& g) const
        {
            const auto body = layout();
            const int count = rowCount(), first = owner.measurement.page * body.pageSize();
            g.setColour (juce::Colour (0xff69d9de));
            for (int i = 0; i < count; ++i)
            {
                const auto& row = owner.measurement.automatic.rows[std::size_t (first + i)];
                if (row.reading.isEmpty() || ! owner.measurement.automatic.lookup (row.origin)) continue;
                const auto box = body.row (i, count).toFloat();
                const float x = box.getRight() - 9.f, y = box.getY() + 9.f;
                juce::Path arrow;
                arrow.startNewSubPath (x - 2.f, y - 4.f);
                arrow.lineTo (x + 2.f, y);
                arrow.lineTo (x - 2.f, y + 4.f);
                g.strokePath (arrow, juce::PathStrokeType (1.6f));
            }
        }
        std::optional<measure_face::PointId> locate (const juce::MouseEvent& e)
        {
            return owner.measurement.hitTestResult (e.getEventRelativeTo (&owner).position,
                                                   measure_face::MeasureLayout (getBounds()).inventory (owner.measurement.automatic.rows.size()));
        }
        void mouseDown (const juce::MouseEvent& e) override
        {
            down = locate (e);
            revision = owner.measurement.automatic.revision;
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            const auto point = down;
            down.reset();
            if (point && revision != owner.measurement.automatic.revision) return owner.changedMeasureChoice();
            if (point && point == locate (e))
                owner.selectResult (*point);
        }
    } resultSurface { *this };
