#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>
#include "../Source/ButterEngine.h"
namespace {
bool comparisonChecks() {
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    processor->prepareToPlay(48000,512);
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditor());
    auto button=[&](const char* id) -> juce::Button* {
        return dynamic_cast<juce::Button*>(editor->getChildComponent(0)->findChildWithID(id));
    };
    auto click=[&](const char* id) { button(id)->onClick(); };
    auto snapshot=[&] {
        juce::MemoryBlock bytes;
        processor->getStateInformation(bytes);
        return juce::AudioProcessor::getXmlFromBinary(bytes.getData(),static_cast<int>(bytes.getSize()));
    };
    auto& params=processor->getParameters();
    juce::AudioBuffer<float> audio(2,512);
    juce::MidiBuffer midi;
    auto feed=[&](int blocks) {
        for(int block=0;block<blocks;++block) {
            for(int i=0;i<512;++i) {
                const auto sample=.16f*std::sin(static_cast<float>(block*512+i)*.13f);
                audio.setSample(0,i,sample);
                audio.setSample(1,i,.6f*sample);
            }
            processor->processBlock(audio,midi);
        }
    };
    auto learn=[&] {
        click("learnMatch");
        feed(340);
        click("learnMatch");
        feed(4);
    };
    if(!button("blindCompare") || button("blindCompare")->isEnabled()) return false;
    params[1]->setValueNotifyingHost(1.f); // Native output 2x.
    learn();
    click("saveA");
    if(button("blindCompare")->isEnabled()) return false;
    params[1]->setValueNotifyingHost(.25f); // Native output 0.5x.
    learn();
    click("saveB");
    if(!button("blindCompare")->isEnabled()) return false;
    auto check=[&](int slot) {
        const auto xml=snapshot();
        const auto gain=slot==0?-6.0206:6.0206;
        return xml && xml->getBoolAttribute("hasMatch")
            && std::abs(xml->getDoubleAttribute("matchDb")-gain)<.03
            && std::abs(params[1]->getValue()-(slot==0?1.f:.25f))<.00001
            && xml->getIntAttribute("lastComparison")==slot;
    };
    if(!check(1)) return false;
    click("recallA");
    if(!check(0)) return false;
    // Confirm each recalled trim actually reaches the audio path.
    auto matchedAudio=[&] {
        feed(1);
        for(int i=0;i<512;++i) {
            const auto expected=.16f*std::sin(static_cast<float>(i)*.13f);
            if(std::abs(audio.getSample(0,i)-expected)>2e-6f) return false;
        }
        return true;
    };
    if(!matchedAudio()) return false;
    click("recallB");
    if(!check(1) || !matchedAudio()) return false;

    // An unsaved tweak is discarded on recall, leaving the saved copy intact.
    params[1]->setValueNotifyingHost(.6f);
    click("recallB");
    if(!check(1)) return false;
    click("blindCompare");
    auto visibleBlindOnly=[&] {
        for(auto* child:editor->getChildComponent(0)->getChildren()) {
            const auto id=child->getComponentID();
            if(child->isVisible()!=(id=="blindOne" || id=="blindTwo" || id=="reveal")) return false;
        }
        return true;
    };
    if(!visibleBlindOnly()) return false;
    const auto first=snapshot()->getIntAttribute("lastComparison");
    if(first<0 || first>1 || !check(first)) return false;
    editor.reset();
    editor.reset(processor->createEditor());
    if(!visibleBlindOnly()) return false;
    if(!button("blindOne")->getToggleState() || button("blindTwo")->getToggleState()) return false;
    int last=first;
    for(const int choice:{0,1,1,0,1}) {
        const auto active=choice==0?"blindOne":"blindTwo";
        const auto inactive=choice==0?"blindTwo":"blindOne";
        click(active);
        last=first ^ choice;
        if(!visibleBlindOnly() || !check(last)
           || !button(active)->getToggleState() || button(inactive)->getToggleState()) return false;
    }
    juce::Image blindImage(juce::Image::ARGB,editor->getWidth(),editor->getHeight(),true);
    juce::Graphics blindGraphics(blindImage); editor->paintEntireComponent(blindGraphics,true);
    if(blindImage.getPixelAt(20,20)!=blindImage.getPixelAt(450,240)) return false;
    auto blindTarget=juce::File::getCurrentWorkingDirectory().getChildFile("ui-blind-compare.png");
    if(auto out=blindTarget.createOutputStream()) {
        out->setPosition(0); out->truncate();
        if(!juce::PNGImageFormat().writeImageToStream(blindImage,*out)) return false;
    } else return false;
    click("reveal");
    if(!button("blindCompare")->isVisible() || button("blindOne")->isVisible() || button("blindTwo")->isVisible()
       || !button(last==0?"recallA":"recallB")->getToggleState() || !check(last)) return false;

    juce::MemoryBlock state;
    processor->getStateInformation(state);
    editor.reset();
    processor.reset(createPluginFilter());
    processor->setStateInformation(state.getData(),static_cast<int>(state.getSize()));
    editor.reset(processor->createEditor());
    if(!button("blindCompare")->isVisible() || !button("blindCompare")->isEnabled()) return false;
    click("recallA");
    auto restored=snapshot();
    if(std::abs(restored->getDoubleAttribute("matchDb")+6.0206)>.03) return false;
    click("recallB");
    restored=snapshot();
    if(std::abs(restored->getDoubleAttribute("matchDb")-6.0206)>=.03) return false;

    const std::array<float,5> editedValues{.3f,.6f,.2f,0.f,1.f};
    for(size_t i=0;i<editedValues.size();++i)
        processor->getParameters()[static_cast<int>(i)]->setValueNotifyingHost(editedValues[i]);
    click("resetMatch");
    click("saveA");
    click("recallB");
    if(!snapshot()->getBoolAttribute("hasMatch")) return false;
    click("recallA");
    if(snapshot()->getBoolAttribute("hasMatch")) return false;
    for(size_t i=0;i<editedValues.size();++i)
        if(std::abs(processor->getParameters()[static_cast<int>(i)]->getValue()-editedValues[i])>.00001) return false;
    return true;
}
}

int main() {
    juce::ScopedJuceInitialiser_GUI init;
    std::unique_ptr<juce::AudioProcessor> p(createPluginFilter());
    if(p->getParameters().size()!=5 || !p->hasEditor()) return 1;
    p->setRateAndBufferSizeDetails(48000,512); p->prepareToPlay(48000,512);
    p->getParameters()[0]->setValueNotifyingHost(.7f);
    juce::MemoryBlock state; p->getStateInformation(state);
    p->getParameters()[0]->setValueNotifyingHost(.1f);
    p->setStateInformation(state.getData(),static_cast<int>(state.getSize()));
    if(std::abs(p->getParameters()[0]->getValue()-.7f)>1e-6f) return 2;
    juce::AudioBuffer<float> audio(2,512);
    for(int ch=0;ch<2;++ch) for(int i=0;i<512;++i) audio.setSample(ch,i,.4f*std::sin(i*.05f));
    juce::MidiBuffer midi; p->processBlock(audio,midi);
    if(!std::isfinite(audio.getMagnitude(0,512)) || audio.getMagnitude(0,512)<.01f) return 3;
    // With no learned gain, the wrapper must be bit-identical to the original
    // engine, including when the host block exceeds the internal scratch size.
    for(bool useDouble : {false,true}) {
        p->setProcessingPrecision(useDouble?juce::AudioProcessor::doublePrecision:juce::AudioProcessor::singlePrecision);
        p->prepareToPlay(48000,1025);
        ButterEngine direct; direct.reset(48000); direct.parameters(.7f,.5f,1);
        if(useDouble) {
            juce::AudioBuffer<double> input(2,1025),expected(2,1025);
            for(int ch=0;ch<2;++ch) for(int i=0;i<1025;++i) input.setSample(ch,i,.3*std::sin(i*.07+ch));
            expected.makeCopyOf(input); double* data[]={expected.getWritePointer(0),expected.getWritePointer(1)};
            direct.processDoubleReplacing(data,data,1025); p->processBlock(input,midi);
            for(int ch=0;ch<2;++ch) for(int i=0;i<1025;++i) if(input.getSample(ch,i)!=expected.getSample(ch,i)) return 20;
        } else {
            juce::AudioBuffer<float> input(2,1025),expected(2,1025);
            for(int ch=0;ch<2;++ch) for(int i=0;i<1025;++i) input.setSample(ch,i,.3f*std::sin(i*.07f+ch));
            expected.makeCopyOf(input); float* data[]={expected.getWritePointer(0),expected.getWritePointer(1)};
            direct.processReplacing(data,data,1025); p->processBlock(input,midi);
            for(int ch=0;ch<2;++ch) for(int i=0;i<1025;++i) if(input.getSample(ch,i)!=expected.getSample(ch,i)) return 21;
        }
    }
    p->setProcessingPrecision(juce::AudioProcessor::singlePrecision); p->prepareToPlay(48000,512);
    // Exercise both meters with a sustained stereo signal before rendering.
    for(int block=0;block<280;++block) {
        for(int i=0;i<512;++i) {
            const auto phase=static_cast<float>(block*512+i);
            audio.setSample(0,i,.9f*std::sin(phase*.05f));
            audio.setSample(1,i,.22f*std::sin(phase*.031f));
        }
        p->processBlock(audio,midi);
    }
    std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditor());
    // A known 2x output gain must learn -6.0206 dB without modifying the DSP.
    p->getParameters()[0]->setValueNotifyingHost(0.f);
    p->getParameters()[1]->setValueNotifyingHost(1.f);
    p->getParameters()[2]->setValueNotifyingHost(1.f);
    p->prepareToPlay(48000,512);
    auto* learn=dynamic_cast<juce::Button*>(editor->getChildComponent(0)->findChildWithID("learnMatch"));
    auto* reset=dynamic_cast<juce::Button*>(editor->getChildComponent(0)->findChildWithID("resetMatch"));
    if(!learn || !reset) return 10;
    learn->onClick();
    auto feed=[&](int blocks) {
        for(int block=0;block<blocks;++block) {
            for(int i=0;i<512;++i) {
                auto value=.2f*std::sin(static_cast<float>(block*512+i)*.13f);
                audio.setSample(0,i,value); audio.setSample(1,i,value*.6f);
            }
            p->processBlock(audio,midi);
        }
    };
    feed(1550);
    for(int i=0;i<512;++i) {
        auto expected=.2f*std::sin(static_cast<float>(1549*512+i)*.13f);
        if(std::abs(audio.getSample(0,i)-expected)>2e-6f) return 18;
    }
    // Compensation is fixed after learning; further processing must retain the trim.
    feed(5);
    juce::MemoryBlock learned; p->getStateInformation(learned);
    auto xml=juce::AudioProcessor::getXmlFromBinary(learned.getData(),static_cast<int>(learned.getSize()));
    if(!xml || !xml->getBoolAttribute("hasMatch") || std::abs(xml->getDoubleAttribute("matchDb")+6.0206)>.03) return 11;
    // Learned adjustment is frozen and restores in a fresh instance.
    std::unique_ptr<juce::AudioProcessor> restored(createPluginFilter());
    restored->setStateInformation(learned.getData(),static_cast<int>(learned.getSize()));
    restored->prepareToPlay(48000,512);
    juce::MemoryBlock savedAgain; restored->getStateInformation(savedAgain);
    auto copy=juce::AudioProcessor::getXmlFromBinary(savedAgain.getData(),static_cast<int>(savedAgain.getSize()));
    if(!copy || std::abs(copy->getDoubleAttribute("matchDb")+6.0206)>.03) return 12;
    // Disabling matching restores the wet output while retaining the learned gain.
    p->getParameters()[3]->setValueNotifyingHost(0.f); feed(5);
    for(int i=0;i<512;++i) {
        auto expected=.4f*std::sin(static_cast<float>(4*512+i)*.13f);
        if(std::abs(audio.getSample(0,i)-expected)>2e-6f) return 22;
    }
    p->getParameters()[3]->setValueNotifyingHost(1.f); feed(5);
    // Relearning measures before the previous compensation, so it must learn -6 dB again.
    learn->onClick(); feed(1550);
    p->getStateInformation(savedAgain);
    copy=juce::AudioProcessor::getXmlFromBinary(savedAgain.getData(),static_cast<int>(savedAgain.getSize()));
    if(!copy || std::abs(copy->getDoubleAttribute("matchDb")+6.0206)>.03) return 23;
    // Recreate the editor to verify the persisted adjustment is visible immediately.
    editor.reset(p->createEditor());
    auto* display=dynamic_cast<juce::Label*>(editor->getChildComponent(0)->findChildWithID("matchReadout"));
    if(!display || !display->getText().contains("-6.0 dB")) return 13;
    // Screenshot the real learned state before clearing it.
    juce::Image image(juce::Image::ARGB,editor->getWidth(),editor->getHeight(),true);
    juce::Graphics g(image); editor->paintEntireComponent(g,true);
    juce::File target=juce::File::getCurrentWorkingDirectory().getChildFile("ui-preview.png");
    if(auto out=target.createOutputStream()) {
        out->setPosition(0); out->truncate();
        if(!juce::PNGImageFormat().writeImageToStream(image,*out)) return 8;
    }
    else return 4;
    auto saved=juce::ImageFileFormat::loadFrom(target);
    if(saved.getWidth()!=editor->getWidth() || saved.getHeight()!=editor->getHeight()) return 9;
    if(editor->getWidth()!=840 || editor->getHeight()!=810) return 5;
    int meters=0;
    for(auto* child:editor->getChildComponent(0)->getChildren()) {
        if(child->getTitle().startsWith("Gain reduction ")) {
            ++meters;
            if(!editor->getLocalBounds().contains(child->getBounds())) return 6;
        }
    }
    if(meters!=2) return 7;
    reset=dynamic_cast<juce::Button*>(editor->getChildComponent(0)->findChildWithID("resetMatch"));
    reset->onClick();
    auto* clearDisplay=dynamic_cast<juce::Label*>(editor->getChildComponent(0)->findChildWithID("matchReadout"));
    if(!clearDisplay || !clearDisplay->getText().contains("--")) return 19;
    feed(4);
    juce::MemoryBlock cleared; p->getStateInformation(cleared);
    auto resetXml=juce::AudioProcessor::getXmlFromBinary(cleared.getData(),static_cast<int>(cleared.getSize()));
    if(!resetXml || resetXml->getBoolAttribute("hasMatch") || resetXml->getDoubleAttribute("matchDb")!=0) return 14;
    if(p->getParameters()[0]->getValue()!=0 || p->getParameters()[1]->getValue()!=1 || p->getParameters()[2]->getValue()!=1) return 15;
    // Internal A/B returns the original samples after its short switching fade.
    p->getParameters()[4]->setValueNotifyingHost(1.f); feed(4);
    for(int i=0;i<512;++i) {
        auto expected=.2f*std::sin(static_cast<float>(3*512+i)*.13f);
        if(audio.getSample(0,i)!=expected || audio.getSample(1,i)!=expected*.6f) return 16;
    }
    // A legacy three-parameter session opens with no learned adjustment.
    xml->removeAttribute("matchDb"); xml->removeAttribute("hasMatch");
    for(int i=xml->getNumChildElements()-1;i>=0;--i) {
        auto* child=xml->getChildElement(i);
        if(child->getStringAttribute("id")=="original" || child->getStringAttribute("id")=="matchEnabled") xml->removeChildElement(child,true);
    }
    restored->getParameters()[4]->setValueNotifyingHost(1.f);
    juce::MemoryBlock legacy; juce::AudioProcessor::copyXmlToBinary(*xml,legacy);
    restored->setStateInformation(legacy.getData(),static_cast<int>(legacy.getSize()));
    restored->getStateInformation(savedAgain);
    copy=juce::AudioProcessor::getXmlFromBinary(savedAgain.getData(),static_cast<int>(savedAgain.getSize()));
    if(copy->getBoolAttribute("hasMatch") || restored->getParameters()[4]->getValue()>.5f) return 17;
    // Exercise each size, render it, and recall the selection in a fresh processor.
    auto* sizeChoice=dynamic_cast<juce::ComboBox*>(editor->getChildComponent(0)->findChildWithID("uiSize"));
    if(!sizeChoice || sizeChoice->getNumItems()!=3 || sizeChoice->getSelectedId()!=2) return 26;
    for(int id : {1,3,2}) {
        sizeChoice->setSelectedId(id,juce::sendNotificationSync);
        const float scale=id==1?.75f:id==3?1.25f:1.f;
        const int width=juce::roundToInt(840*scale),height=juce::roundToInt(810*scale);
        if(editor->getWidth()!=width || editor->getHeight()!=height) return 27;
        auto* panel=editor->getChildComponent(0);
        for(auto* child:panel->getChildren()) {
            const auto bounds=editor->getLocalArea(panel,child->getBounds());
            if(!editor->getLocalBounds().contains(bounds)) return 28;
            const auto centre=editor->getLocalPoint(child,child->getLocalBounds().getCentre());
            if(editor->getComponentAt(centre)==editor.get()) return 29;
        }
        juce::Image scaled(juce::Image::ARGB,width,height,true);
        juce::Graphics graphics(scaled); editor->paintEntireComponent(graphics,true);
        auto file=juce::File::getCurrentWorkingDirectory().getChildFile("ui-size-"+juce::String(id)+".png");
        if(auto stream=file.createOutputStream()) {
            stream->setPosition(0); stream->truncate();
            if(!juce::PNGImageFormat().writeImageToStream(scaled,*stream)) return 30;
        } else return 31;
        juce::MemoryBlock sized; p->getStateInformation(sized);
        restored->setStateInformation(sized.getData(),static_cast<int>(sized.getSize()));
        std::unique_ptr<juce::AudioProcessorEditor> recalled(restored->createEditor());
        if(recalled->getWidth()!=width || recalled->getHeight()!=height) return 32;
        auto* recalledChoice=dynamic_cast<juce::ComboBox*>(recalled->getChildComponent(0)->findChildWithID("uiSize"));
        if(!recalledChoice || recalledChoice->getSelectedId()!=id) return 33;
        editor.reset(); editor.reset(p->createEditor());
        sizeChoice=dynamic_cast<juce::ComboBox*>(editor->getChildComponent(0)->findChildWithID("uiSize"));
        if(!sizeChoice || sizeChoice->getSelectedId()!=id || editor->getWidth()!=width || editor->getHeight()!=height) return 35;
    }
    // Older sessions have no size property and open at the original dimensions.
    copy->removeAttribute("uiSize");
    juce::MemoryBlock oldSize; juce::AudioProcessor::copyXmlToBinary(*copy,oldSize);
    restored->setStateInformation(oldSize.getData(),static_cast<int>(oldSize.getSize()));
    std::unique_ptr<juce::AudioProcessorEditor> legacyEditor(restored->createEditor());
    if(legacyEditor->getWidth()!=840 || legacyEditor->getHeight()!=810) return 34;
    editor.reset(); p->releaseResources();
    if(!comparisonChecks()) {
        std::cerr<<"A/B settings, separate LUFS, or blind comparison check failed\n";
        return 36;
    }
    std::cout<<"Parameter state round-trip, stereo processing, editor render and blind comparison passed\n";
}
