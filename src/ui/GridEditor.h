#pragma once
#include "Uikit.h"
#include <vector>

namespace td
{
/** A small editable table: text cells, drop-down cells and tick-box cells, driven by lambdas. */
class GridEditor : public juce::Component, private juce::TableListBoxModel
{
public:
    enum class Type { Text, ReadOnly, Combo, Toggle, Button };   // Button: get() = caption, set() is called on click

    struct Column
    {
        juce::String title;
        int width = 120;
        Type type = Type::Text;
        std::function<juce::String (int row)> get;
        std::function<void (int row, const juce::String& value)> set;
        juce::StringArray items;                              // for Type::Combo
        std::function<juce::StringArray (int row)> itemsFor;  // optional per-row items
    };

    GridEditor()
    {
        table.setModel (this);
        table.setRowHeight (26);
        table.setColour (juce::ListBox::backgroundColourId, theme::window);
        table.getHeader().setStretchToFitActive (false);
        addAndMakeVisible (table);
        addChildComponent (dropLine);
    }

    /** 4.1.0 (asked for on 6 December 2026: "click and drag them into a new order rather than having to click move up or move down each time. I
        should also be able to SHIFT click multiple tracks and move them as a group"): with this set, rows can be dragged up and down. A line shows
        where they will go; letting go calls it with the rows that move (top to bottom: the dragged row, or every selected row when the dragged one
        is one of them) and the row they are put in front of (the number of rows = after the last). The owner moves them and selects them again. */
    std::function<void (std::vector<int> rows, int insertBefore)> onReorder;

    /** Called on right-click: add menu items (each with its own action) for the row. */
    std::function<void (int row, juce::PopupMenu&)> addContextItems;
    /** Called when the Delete / Backspace key is pressed with a row selected. */
    std::function<void (int row)> onDeleteKey;
    /** 3.86.0: several rows can be selected - Ctrl+click adds or takes away one, Shift+click selects everything from the last row clicked to this one.
        With this on, the Delete key calls onDeleteRows (when set) with every selected row instead of onDeleteKey with one. Off by default. */
    void setMultipleSelection (bool on) { multi = on; table.setMultipleSelectionEnabled (on); }
    std::function<void (std::vector<int> rows)> onDeleteRows;
    /** The selected rows, top to bottom. */
    std::vector<int> getSelectedRows() const
    {
        std::vector<int> out;
        const auto set = table.getSelectedRows();
        for (int i = 0; i < set.size(); ++i) if (juce::isPositiveAndBelow (set[i], rowCount ? rowCount() : 0)) out.push_back (set[i]);
        return out;
    }
    void selectRow (int r) { table.selectRow (r); }
    void deselectAll() { table.deselectAllRows(); }
    void addToSelection (int r) { table.selectRow (r, true, false); }
    void setRowCountProvider (std::function<int()> f) { rowCount = std::move (f); }
    void addColumn (Column c)
    {
        cols.push_back (std::move (c));
        table.getHeader().addColumn (cols.back().title, (int) cols.size(), cols.back().width, 30, 600,
                                     juce::TableHeaderComponent::notResizableOrSortable);
    }
    void refresh() { table.updateContent(); table.repaint(); }
    int getSelectedRow() const { return table.getSelectedRow(); }
    void resized() override { table.setBounds (getLocalBounds()); }

private:
    class Cell : public juce::Component
    {
    public:
        explicit Cell (GridEditor& o) : owner (o)
        {
            addChildComponent (label); addChildComponent (combo); addChildComponent (toggle); addChildComponent (button);
            button.onClick = [this] { if (! updating) { owner.table.selectRow (row); commit ({}); } };
            label.setEditable (false, true, false);
            label.setColour (juce::Label::textColourId, theme::text);
            label.onTextChange = [this] { if (! updating) commit (label.getText()); };
            combo.onChange = [this] { if (! updating) commit (combo.getText()); };
            toggle.onClick = [this] { if (! updating) commit (toggle.getToggleState() ? "1" : "0"); };
            addMouseListener (this, true);       // also hear clicks on the child label / combo / tick box
        }
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (! juce::isPositiveAndBelow (row, owner.getNumRows())) return;     // (3.46.1: see commit)
            // 4.1.0: a row can be taken hold of by its text (not by a button, a list or a tick box, nor while its text is being typed)
            const bool onControl = e.eventComponent == &button || button.isParentOf (e.eventComponent) || e.eventComponent == &combo || combo.isParentOf (e.eventComponent)
                                   || e.eventComponent == &toggle || toggle.isParentOf (e.eventComponent) || label.isBeingEdited();
            owner.dragRow = owner.onReorder && ! onControl && ! e.mods.isPopupMenu() ? row : -1;
            owner.collapseOnUp = -1;
            if (owner.multi && owner.dragRow >= 0 && ! e.mods.isAnyModifierKeyDown() && owner.table.isRowSelected (row) && owner.table.getNumSelectedRows() > 1)
            {
                owner.collapseOnUp = row;                                         // (one of several selected: they stay selected in case this is the start of a drag;
                return;                                                           //  a plain click selects this row alone when the button comes up)
            }
            // 3.86.0: with several rows allowed, Ctrl / Shift + click select as everywhere else; a right-click on a row that is already one of the
            // selected ones keeps them all (its menu can then act on them all); a click on a row's own button acts on that row alone (button.onClick)
            if (! owner.multi) owner.table.selectRow (row);
            else if (e.mods.isPopupMenu()) { if (! owner.table.isRowSelected (row)) owner.table.selectRow (row); }
            else if (e.eventComponent == &button || button.isParentOf (e.eventComponent)) {}
            else if (e.mods.isCommandDown() || e.mods.isShiftDown()) owner.table.selectRowsBasedOnModifierKeys (row, e.mods, false);
            else owner.table.selectRow (row);                                                // (a plain click: this row alone)
            if (e.mods.isPopupMenu() && owner.addContextItems)
            {
                juce::PopupMenu m;
                owner.addContextItems (row, m);
                if (m.getNumItems() > 0) m.showMenuAsync (juce::PopupMenu::Options());
            }
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (owner.dragRow < 0 || (! owner.dragging && e.getDistanceFromDragStart() < 6)) return;
            owner.dragMove (e.getEventRelativeTo (&owner.table).getPosition());
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (owner.dragging) owner.dragEnd();
            else if (owner.collapseOnUp >= 0 && e.mouseWasClicked() && juce::isPositiveAndBelow (owner.collapseOnUp, owner.getNumRows())) owner.table.selectRow (owner.collapseOnUp);
            owner.dragRow = owner.collapseOnUp = -1;
        }
        void update (int r, int c)
        {
            row = r; col = c;
            auto& cd = owner.cols[(size_t) c];
            updating = true;
            const auto v = cd.get ? cd.get (r) : juce::String();
            label.setVisible (cd.type == Type::Text || cd.type == Type::ReadOnly);
            combo.setVisible (cd.type == Type::Combo);
            toggle.setVisible (cd.type == Type::Toggle);
            button.setVisible (cd.type == Type::Button);
            label.setInterceptsMouseClicks (cd.type == Type::Text, false);        // a plain label must not swallow the click that selects the row
            label.setEditable (false, cd.type == Type::Text, false);
            if (cd.type == Type::Combo)
            {
                combo.clear (juce::dontSendNotification);
                combo.addItemList (cd.itemsFor ? cd.itemsFor (r) : cd.items, 1);
                combo.setText (v, juce::dontSendNotification);
            }
            else if (cd.type == Type::Toggle) toggle.setToggleState (v == "1", juce::dontSendNotification);
            else if (cd.type == Type::Button) button.setButtonText (v);
            else label.setText (v, juce::dontSendNotification);
            updating = false;
        }
        void resized() override { auto b = getLocalBounds().reduced (3, 2); label.setBounds (b); combo.setBounds (b); toggle.setBounds (b); button.setBounds (b.reduced (2, 0)); }
    private:
        void commit (const juce::String& v)
        {
            // 3.46.1: the list behind the table can have got shorter (the audio device changed, an undo) a moment before the table is told: a value
            // typed into a row that is no longer there is dropped - the setters write straight into the project's lists by the row's number.
            if (! juce::isPositiveAndBelow (row, owner.getNumRows())) return;
            auto& cd = owner.cols[(size_t) col];
            if (cd.set) cd.set (row, v);
        }
        GridEditor& owner;
        juce::Label label; juce::ComboBox combo; juce::ToggleButton toggle; juce::TextButton button;
        int row = 0, col = 0; bool updating = false;
    };

    int getNumRows() override { return rowCount ? rowCount() : 0; }
    void paintRowBackground (juce::Graphics& g, int row, int, int, bool selected) override
    {
        g.fillAll (selected ? theme::selected : (row & 1) ? theme::rowAlt : theme::window);
    }
    void paintCell (juce::Graphics&, int, int, int, int, bool) override {}
    void deleteKeyPressed (int lastRowSelected) override
    {
        if (multi && onDeleteRows) { auto rows = getSelectedRows(); if (! rows.empty()) onDeleteRows (std::move (rows)); return; }
        if (onDeleteKey && lastRowSelected >= 0) onDeleteKey (lastRowSelected);
    }
    juce::Component* refreshComponentForCell (int row, int columnId, bool, juce::Component* existing) override
    {
        auto* c = dynamic_cast<Cell*> (existing);
        if (c == nullptr) c = new Cell (*this);
        c->update (row, columnId - 1);
        return c;
    }

    // ---- 4.1.0: dragging rows into a new order (onReorder)
    struct DropLine : juce::Component
    {
        DropLine() { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override
        {
            g.setColour (theme::accent); g.fillRect (getLocalBounds().withSizeKeepingCentre (getWidth(), 3));
            juce::Path p; p.addTriangle (0.0f, 0.0f, 7.0f, (float) getHeight() * 0.5f, 0.0f, (float) getHeight()); g.fillPath (p);
        }
    };
    /** The rows that go along with the one being dragged, top to bottom. */
    std::vector<int> draggedRows() const
    {
        if (multi && table.isRowSelected (dragRow)) return getSelectedRows();
        return { dragRow };
    }
    void dragMove (juce::Point<int> inTable)
    {
        const int n = getNumRows();
        if (! juce::isPositiveAndBelow (dragRow, n)) return;
        if (! dragging)
        {
            dragging = true;
            if (! table.isRowSelected (dragRow)) table.selectRow (dragRow);          // (a row that was not selected: it is the one that moves)
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        }
        // near the top or the bottom of the list: it scrolls along
        const int headH = table.getHeader().getHeight();
        if (inTable.y < headH + 14) table.scrollToEnsureRowIsOnscreen (juce::jmax (0, dropBefore - 2));
        else if (inTable.y > table.getHeight() - 14) table.scrollToEnsureRowIsOnscreen (juce::jmin (n - 1, dropBefore + 1));
        dropBefore = juce::jlimit (0, n, table.getInsertionIndexForPosition (inTable.x, juce::jlimit (headH + 1, juce::jmax (headH + 1, table.getHeight() - 2), inTable.y)));
        const auto rowBox = dropBefore < n ? table.getRowPosition (dropBefore, true) : table.getRowPosition (n - 1, true).translated (0, table.getRowHeight());
        const int y = juce::jlimit (headH, juce::jmax (headH, table.getHeight() - 4), rowBox.getY() + table.getY());
        dropLine.setBounds (table.getX(), y - 4, juce::jmax (20, table.getWidth() - 12), 9);
        dropLine.setVisible (true); dropLine.toFront (false);
    }
    void dragEnd()
    {
        const auto rows = draggedRows();
        const int to = dropBefore;
        dragging = false; dropLine.setVisible (false);
        setMouseCursor (juce::MouseCursor::NormalCursor);
        if (rows.empty() || ! onReorder) return;
        // (dropped where they already are: in front of the first of an unbroken run, or just after its last)
        const bool run = rows.back() - rows.front() + 1 == (int) rows.size();
        if (run && to >= rows.front() && to <= rows.back() + 1) return;
        onReorder (rows, to);
    }
    DropLine dropLine;
    int dragRow = -1, collapseOnUp = -1, dropBefore = 0; bool dragging = false;

    juce::TableListBox table;
    std::vector<Column> cols;
    std::function<int()> rowCount;
    bool multi = false;                 // (setMultipleSelection: JUCE's list box does not say)
};
} // namespace td
