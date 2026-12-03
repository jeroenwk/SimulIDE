/***************************************************************************
 *   Scenarios pane (specs/scenarios.md): a tab of the bottom pane         *
 ***( see copyright.txt file at root folder )*******************************/

// The circuit's scenarios, one row each: ● when the circuit is in it now, name, description,
// how many settings. Save current (+) captures the controls as a new scenario; Apply (or
// double-click, Enter, the context menu) sets them; Update captures again into the selected
// one; Edit (Space) opens the name and multiline description dialog; Backspace deletes after
// a question.

#ifndef SCENARIOPANE_H
#define SCENARIOPANE_H

#include <QWidget>

class QTreeWidget;
class QTreeWidgetItem;
class QLabel;
class QTimer;
class Scenarios;

class ScenarioPane : public QWidget
{
    Q_OBJECT
    public:
        ScenarioPane( QWidget* parent );

        void follow();          // The current circuit's scenarios (after new / open)

    protected:
        bool eventFilter( QObject* obj, QEvent* ev ) override;

    private:
        void fill();
        void markActive();      // ● on the scenarios the circuit matches now
        QString selectedName();
        void saveNew();
        void applySelected();
        void editSelected();
        void updateSelected();
        bool editDialog( const QString& title, QString& name, QString& desc, const QString& current,
                         const struct Scenario& scen );
        static QString countText( const struct Scenario& s );
        static QString tipText( const QStringList& diffs );
        void refocus();
        void select( const QString& name );
        void deleteSelected();
        void contextMenu( const QPoint& pos );

        QTreeWidget* m_tree;
        QLabel*      m_empty;
        QTimer*      m_timer;
        Scenarios*   m_scen = nullptr;
        bool m_filling = false;
};

#endif
