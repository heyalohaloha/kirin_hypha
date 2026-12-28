// Included in attachPlanControls. A released button still belongs to the offer seen on mouse-down.
        const auto bind = [this] (Button& b, std::optional<RequestStamp>& stamp, bool automatic)
        {
            b.onStateChange = [this, &b, &stamp] {
                if (b.isDown()) stamp = RequestStamp { signalGeneration, measureFileModeRevision };
            };
            b.onClick = [this, &b, &stamp, automatic] {
                const auto offered = stamp.value_or (RequestStamp { signalGeneration, measureFileModeRevision });
                stamp.reset();
                const auto showUnaccepted = [this, automatic] {
                    if (! onActionNotice && ! onActionRefusal) return;
                    const auto code = measureBlockCode();
                    const auto observed = code.startsWith ("BLOCKED ") && code != "BLOCKED ADMISSION";
                    refuseAction (observed ? i18n::tr (measure_face::MeasureLayout::blockText (code)) : refusalText (automatic));
                };
                if (measureDisclosureBlocked) return;
                if (! b.isVisible() || ! b.isEnabled() || ! measurePanelVisible())
                    return showUnaccepted();
                if (openDeviceBufferChoice (b)) return;
                if (offered.generation == 0 || offered.generation != signalGeneration)
                {
                    if (automatic) observeRejectedLogicAutoPress (offered.generation);
                    showUnaccepted();
                    return;
                }
                const auto prior = autoBodyView (measurement.automatic);
                if (! requestProductStart (automatic, offered.generation, offered.revision))
                    showUnaccepted();
                else
                {
                    clearAutoBodyReturn();
                    if (automatic) autoBodyReturn.acceptedLocalBody (offered.revision, prior);
                    if (onActionNotice)
                        onActionNotice (i18n::tr (measure_face::MeasureLayout::acceptedRequest()));
                }
            };
        };
        bind (runAuto, autoStamp, true);
        bind (repeatPlan, repeatStamp, false);
