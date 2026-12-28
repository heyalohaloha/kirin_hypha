// Included once inside the view class, from MeasurePlanControlsLayout.h.
// QUICK と FULL は、押す前にいつも両方を並べて見せる。止まって続きがある時は「続きから」も並ぶ。
// 選んでいる物は釦の形と金の字で分かる。測っている間は隠し、どちらを測るかは上の帯が言う。
    Button autoResume { "Resume", false }, autoQuick { "QUICK", false }, autoFull { "FULL", false };
    void chooseAutoList (std::uint8_t plan)
    {
        if (measurement.automatic.continuing) chooseAutoContinuation (false); // a list choice starts over
        chooseAutoPlanForNextRun (plan);
    }
    template <typename Attach> void attachAutoPlanChoice (const Attach& attach)
    {
        attach (autoResume, "measure-auto-plan-resume");
        attach (autoQuick, "measure-auto-plan-quick");
        attach (autoFull, "measure-auto-plan-full");
        autoResume.onClick = [this] { chooseAutoContinuation (true); };
        autoQuick.onClick = [this] { chooseAutoList (0); };
        autoFull.onClick = [this] { chooseAutoList (1); };
    }
    // The choices sit after Stop (and after Save result when shown). Times are
    // left out first; where the names do not fit either, MENU carries the choice
    // and the project keeps the last one.
    void showAutoPlanChoice (juce::Rectangle<int> row)
    {
        measurement.autoPlanMinutes = autoPlanListMinutes[autoPlanChoice == 1 ? 1 : 0]; // the question names it too
        if (measurement.active()) return;
        const bool saved = measureFileControlReady && acceptsMeasureFilePresentation (measureFileToken);
        auto room = measure_face::AutoActionStrip (row, saved, measurement.resultsRoom, measurement.autoRunExtra).help;
        const bool resumes = measurement.automatic.resumable, over = measurement.automatic.continuing;
        const std::array<Button*, 3> buttons { &autoResume, &autoQuick, &autoFull };
        std::array<juce::String, 3> full, text;
        std::array<int, 3> width {};
        full[0] = i18n::tr ("Carry on");
        // QUICK and FULL are names, like AUTO, SOUND and SIGNAL; only the time is translated.
        for (std::size_t list = 0; list < 2; ++list)
        {
            const juce::String name (list == 1 ? "FULL" : "QUICK");
            const int minutes = autoPlanListMinutes[list];
            full[list + 1] = minutes <= 0 ? name
                : name + " " + i18n::tr ("about {minutes} min").replace ("{minutes}", juce::String (minutes));
        }
        int total = 0;
        for (const bool timed : { true, false })
        {
            total = 0;
            for (std::size_t i = resumes ? 0 : 1; i < 3; ++i)
            {
                text[i] = timed || i == 0 ? full[i] : juce::String (i == 2 ? "FULL" : "QUICK");
                width[i] = measure_face::signalButtonWidth (presentationContext(), text[i], 44) + 4;
                total += width[i];
            }
            if (total <= room.getWidth()) break;
        }
        if (total > room.getWidth()) return;
        const auto about = i18n::tr ("Choose what AUTO measures before you press it.");
        const auto again = i18n::tr ("Press, and the button on the left measures from the first item.");
        for (std::size_t i = resumes ? 0 : 1; i < 3; ++i)
        {
            auto& button = *buttons[i];
            button.setButtonText (text[i]);
            button.setTitle (full[i]);
            button.setDescription (over && i > 0 ? again : about);
            button.setTooltip (over && i > 0 ? again : about);
            button.setToggleState (i == 0 ? over : ! over && autoPlanChoice == i - 1, juce::dontSendNotification);
            button.setBounds (room.removeFromLeft (width[i]).reduced (1, 1));
            button.setVisible (true);
        }
        measurement.autoChoiceWidth = total;
    }
