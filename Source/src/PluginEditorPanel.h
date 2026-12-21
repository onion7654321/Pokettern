#pragma once
#include "Roll.h"

namespace pp {
class PluginEditorPanel final : public Component, private ComponentListener, private KeyListener {
public:
    PluginEditorPanel(String name,std::unique_ptr<AudioProcessorEditor> plugin,bool initiallyPinned)
        : editor(std::move(plugin)), title(std::move(name)) {
        setOpaque(true);
        for(auto* control:{&pin,&power,&settings,&close}) {
            control->getProperties().set("smallIcon",true);
            addAndMakeVisible(*control);
        }
        pin.setTooltip("Keep this editor open beside other plug-ins");
        pin.setClickingTogglesState(true);
        pin.setToggleState(initiallyPinned,dontSendNotification);
        pin.onClick=[this]{
            if(isOnDesktop())setAlwaysOnTop(pinned());
            if(pinChanged)pinChanged();
        };
        power.onClick=[this]{if(togglePower)togglePower();};
        settings.setTooltip("Plug-in settings");
        settings.onClick=[this]{if(openSettings)openSettings(settings);};
        close.setTooltip("Close plug-in editor");
        close.onClick=[this]{hideEditor();};
        addAndMakeVisible(view);
        view.setScrollBarThickness(9);
        view.setViewedComponent(editor.get(),false);
        editor->addComponentListener(this);
        addKeyListener(this);
    }
    ~PluginEditorPanel() override {
        if(isOnDesktop())removeFromDesktop();
        setLookAndFeel(nullptr);
        removeKeyListener(this);
        editor->removeComponentListener(this);
        view.setViewedComponent(nullptr,false);
    }
    std::function<void(bool,bool)> transportSpace;
    bool keyPressed(const KeyPress& key,Component* from) override {
        if(!transportSpace || key.getKeyCode()!=KeyPress::spaceKey || key.getModifiers().isAltDown() ||
           dynamic_cast<TextEditor*>(from) || dynamic_cast<TextEditor*>(Component::getCurrentlyFocusedComponent()))return false;
        const auto mods=key.getModifiers();
        transportSpace(mods.isCtrlDown() || mods.isCommandDown(),mods.isShiftDown());
        return true;
    }
    std::function<void()> togglePower,pinChanged;
    void showEditor(){
        setVisible(true);toFront(true);
    }
    void hideEditor(){setVisible(false);}
    void trackSelected(bool selected){
        if(!selected && !pinned())hideEditor();
    }
    bool detached() const {return isOnDesktop();}
    void toggleDetached() {
        finishDrag();
        if(isOnDesktop()){
            removeFromDesktop();
            setAlwaysOnTop(false);
            if(dockParent){dockParent->addAndMakeVisible(*this);resetPosition();toFront(true);}
            return;
        }
        auto* parent=getParentComponent();
        if(!parent)return;
        dockParent=parent;
        const auto at=getScreenPosition();
        setLookAndFeel(&getLookAndFeel());
        parent->removeChildComponent(this);
        addToDesktop(0);
        setTopLeftPosition(at);
        setAlwaysOnTop(pinned());showEditor();
    }
    std::function<void(Component&)> openSettings;
    bool pinned() const {return pin.getToggleState();}
    void setPowered(bool on) {
        power.setToggleState(on,dontSendNotification);
        power.setTooltip(on?"Turn plug-in off":"Turn plug-in on");
    }
    bool forwardPreset(const File& file,Point<int> point){
        auto* node=getComponentAt(point);
        StringArray paths{file.getFullPathName()};
        while(node && node!=this){
            if(auto* target=dynamic_cast<FileDragAndDropTarget*>(node);target && target->isInterestedInFileDrag(paths)){
                const auto at=node->getLocalPoint(this,point);
                target->filesDropped(paths,at.x,at.y);
                return true;
            }
            node=node->getParentComponent();
        }
        return false;
    }
    void resetPosition(){fitToEditor(true);}
    void parentSizeChanged() override {fitToEditor(false);}
    void visibilityChanged() override {
        if(!isVisible())finishDrag();
       #if JUCE_LINUX || JUCE_BSD
        if(!isVisible() && view.getViewedComponent()){
            hiddenScrollPosition=view.getViewPosition();
            view.setViewedComponent(nullptr,false);
        }else if(isVisible() && !view.getViewedComponent()){
            view.setViewedComponent(editor.get(),false);
            view.setViewPosition(hiddenScrollPosition);
            updateScrollBars();
        }
       #endif
    }
    void moved() override {
        if(view.getViewedComponent() && !contentHidden)syncEmbeddedBounds(*editor);
    }
    void paint(Graphics& g) override {
        g.fillAll(ui::panel);
        g.setColour(ui::text);g.setFont(ui::font(12,true));
        g.drawText(title,9,0,jmax(0,getWidth()-129),header,Justification::centredLeft,true);
        if(contentHidden){
            g.setColour(ui::dim);g.setFont(ui::font(12));
            g.drawText("Release to place the editor",getLocalBounds().withTrimmedTop(header),Justification::centred);
        }
        g.setColour(ui::line);g.drawRect(getLocalBounds());
    }
    void resized() override {
        auto bounds=getLocalBounds().reduced(1);
        auto tools=bounds.removeFromTop(header);
        for(auto* control:{&close,&settings,&power,&pin})control->setBounds(tools.removeFromRight(29).reduced(1));
        view.setBounds(bounds);
        updateScrollBars();
    }
    void mouseDown(const MouseEvent& e) override {
        if(e.y<=header && e.mods.isLeftButtonDown())
            dragOffset=parentPoint(e.getScreenPosition())-getPosition();
    }
    void mouseDrag(const MouseEvent& e) override {
        if(!dragOffset || !e.mouseWasDraggedSinceMouseDown())return;
        if(!dragging){
            dragging=true;
            // Docked editors embed a native child window; hide it while the frame follows the cursor.
            if(!isOnDesktop() && view.isVisible()){view.setVisible(false);contentHidden=true;repaint();}
        }
        setTopLeftPosition(keepHeaderVisible(parentPoint(e.getScreenPosition())-*dragOffset,workspaceBounds()));
    }
    void mouseUp(const MouseEvent&) override {finishDrag();}
private:
    static constexpr int header=29;
    std::unique_ptr<AudioProcessorEditor> editor;
    String title;
    Viewport view;
    std::optional<Point<int>> dragOffset;
    bool dragging=false,contentHidden=false;
    Component::SafePointer<Component> dockParent;
    Point<int> parentPoint(Point<int> screen) const {
        const auto* parent=getParentComponent();
        return parent?parent->getLocalPoint(nullptr,screen):screen;
    }
   #if JUCE_LINUX || JUCE_BSD
    Point<int> hiddenScrollPosition;
   #endif
    TextButton pin{"Pin"},power{"Power"},settings{"Plug-in settings"},close{"Close"};

    void componentMovedOrResized(Component&,bool positionChanged,bool sizeChanged) override {
        if(sizeChanged){fitToEditor(false);updateScrollBars();}
        if(positionChanged && view.getViewedComponent() && !contentHidden)syncEmbeddedBounds(*editor);
    }
    void updateScrollBars() {
        view.setScrollBarsShown(view.getHeight()<editor->getHeight(),view.getWidth()<editor->getWidth());
    }
    static void syncEmbeddedBounds(Component& item) {
       #if JUCE_WINDOWS
        if(auto* native=dynamic_cast<HWNDComponent*>(&item))native->updateHWNDBounds();
       #elif JUCE_MAC
        if(auto* native=dynamic_cast<NSViewComponent*>(&item))native->resizeViewToFit();
       #elif JUCE_LINUX || JUCE_BSD
        if(auto* native=dynamic_cast<XEmbedComponent*>(&item))native->updateEmbeddedBounds();
       #endif
        for(auto* child:item.getChildren())syncEmbeddedBounds(*child);
    }
    void finishDrag() {
        dragOffset.reset();dragging=false;
        if(contentHidden){
            contentHidden=false;view.setVisible(true);
            if(view.getViewedComponent())syncEmbeddedBounds(*editor);
        }
        editor->repaint();
    }
    Rectangle<int> workspaceBounds() const {
        if(!getParentComponent()){
            const auto* display=Desktop::getInstance().getDisplays().getDisplayForRect(getScreenBounds());
            return isOnDesktop() && display?display->userArea.reduced(7):Rectangle<int>{};
        }
        auto space=getParentComponent()->getLocalBounds().reduced(7);
        space.removeFromTop(72);
        space.removeFromBottom(27);
        return space;
    }
    Point<int> keepHeaderVisible(Point<int> at,Rectangle<int> space) const {
        if(space.isEmpty())return at;
        const int visible=jmin(145,jmin(getWidth(),space.getWidth()));
        return {jlimit(space.getX()-getWidth()+visible,space.getRight()-visible,at.x),
                jlimit(space.getY(),jmax(space.getY(),space.getBottom()-header),at.y)};
    }
    void fitToEditor(bool centre) {
        const auto space=workspaceBounds();
        if(space.isEmpty())return;
        int width=jmax(180,editor->getWidth()+2);
        int height=jmax(1,editor->getHeight())+header+2;
        // A large native editor can be scrolled without changing its size or aspect ratio.
        if(height>space.getHeight())width+=view.getScrollBarThickness();
        if(width>space.getWidth())height+=view.getScrollBarThickness();
        width=jmin(width,space.getWidth());
        height=jmin(height,space.getHeight());
        const auto at=centre?space.getCentre()-Point<int>(width/2,height/2):getPosition();
        if(dragging){setSize(width,height);return;}
        const int x=centre?at.x:jlimit(space.getX()-width+jmin(width,145),space.getRight()-jmin(width,145),at.x);
        const int y=jlimit(space.getY(),jmax(space.getY(),space.getBottom()-header),at.y);
        setBounds(x,y,width,height);
    }
};
}
