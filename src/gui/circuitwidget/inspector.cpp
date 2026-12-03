/***************************************************************************
 *   Live inspection (specs/live-inspect.md)                              *
 ***( see copyright.txt file at root folder )*******************************/

#include <cmath>
#include <algorithm>
#include <QApplication>
#include <QKeyEvent>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QCursor>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QSet>
#include <QSettings>
#include <QRegularExpression>
#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QGridLayout>
#include <QVBoxLayout>

#include "inspector.h"
#include "circuitview.h"
#include "circuit.h"
#include "component.h"
#include "pin.h"
#include "simulator.h"
#include "triggers.h"
#include "theme.h"
#include "appfonts.h"
#include "mainwindow.h"
#include "circuitwidget.h"
#include "connector.h"
#include "connectorline.h"
#include "currentflow.h"

#define tr(str) simulideTr("Inspector",str)

//--- Sampler (simulation worker) -------------------------------------------

void InspectSampler::setup( const QList<InspectChannel>& ch )
{
    m_nCh = 0;
    if( m_buf.size() != (size_t)capacity ) m_buf.resize( capacity );
    m_head = m_count = 0;
    m_next = 0;
    int n = qMin( (int)ch.size(), maxCh );
    for( int k=0; k<n; ++k ) m_ch[k] = { ch[k].kind, ch[k].a, ch[k].b, ch[k].w };
    m_nCh = n;
}

void InspectSampler::stepSettled()
{
    int n = m_nCh;                                    // stop() from the GUI: read once
    if( !n || m_buf.empty() ) return;
    uint64_t t = Simulator::self()->circTime();
    if( m_count ){                                    // Time went back (restart, going back): start over
        const Sample& last = m_buf[ ( m_head-1+capacity ) % capacity ];
        if( t < last.t ){ m_count = 0; m_next = 0; }
    }
    if( t < m_next ) return;
    m_next = t + m_dt;
    Sample& s = m_buf[ m_head ];
    s.t = t;
    for( int k=0; k<n; ++k )
    {
        const Ch& c = m_ch[k];
        Pin* a = c.a; Pin* b = c.b;
        if( c.kind == 'V' ) s.val[k] = ( a && a->isConnected() ? a->getVoltage() : 0 )-( b && b->isConnected() ? b->getVoltage() : 0 );
        else if( !c.w.isEmpty() ){                     // A wire: the pins of its net, weighed
            double sum = 0;
            for( const auto& pw : c.w ) if( pw.first->isConnected() ) sum += pw.second*pw.first->getCurrent();
            s.val[k] = sum;
        }
        else s.val[k] = a && a->isConnected() ? a->getCurrent() : 0;
    }
    m_head = ( m_head+1 ) % capacity;
    if( m_count < capacity ) m_count++;
}

void InspectSampler::copy( uint64_t from, std::vector<Sample>& out ) const
{
    out.clear();
    int start = ( m_head-m_count+capacity ) % capacity;
    for( int k=0; k<m_count; ++k )
    {
        const Sample& s = m_buf[ ( start+k ) % capacity ];
        if( s.t >= from ) out.push_back( s );
    }
}

//--- Popup ------------------------------------------------------------------

class InspectPopup : public QWidget
{
    public:
        InspectPopup( QWidget* parent ) : QWidget( parent )
        {
            setAttribute( Qt::WA_TransparentForMouseEvents );
            setAttribute( Qt::WA_TranslucentBackground );
            setAutoFillBackground( false );
        }

        void setRows( QString title, const QList<InspectRow>& rows )
        {
            if( title == m_title && sameRows( rows ) ) return;
            m_title = title;
            m_rows  = rows;
            relayout();
            update();
        }
        struct Trace { QString name; char kind; int ch; };
        void setScope( const QList<Trace>& traces, QString mode,
                       const std::vector<InspectSampler::Sample>& s, uint64_t t0, uint64_t span, uint64_t now, bool trig,
                       double freq )
        {
            m_freq = freq;
            bool relay = traces.size() != m_traces.size();
            m_traces = traces; m_mode = mode;
            m_s = s; m_t0 = t0; m_span = span ? span : 1; m_now = now; m_trig = trig;
            if( relay ) relayout();
            update();
        }
        void setPaused( bool p ){ if( p != m_paused ){ m_paused = p; update(); } }
        void setLevel( double level, char kind, bool manual, bool line )
        {
            if( level == m_level && kind == m_levelKind && manual == m_levelManual && line == m_levelLine ) return;
            m_level = level; m_levelKind = kind; m_levelManual = manual; m_levelLine = line;
            update();
        }
        bool hasScope() { return !m_traces.isEmpty(); }
        void noScope()
        {
            if( m_traces.isEmpty() ) return;
            m_traces.clear();
            m_s.clear();
            relayout();
            update();
        }

    protected:
        void paintEvent( QPaintEvent* ) override;

    private:
        bool sameRows( const QList<InspectRow>& r )
        {
            if( r.size() != m_rows.size() ) return false;
            for( int k=0; k<r.size(); ++k )
                if( r[k].name != m_rows[k].name || r[k].value != m_rows[k].value ) return false;
            return true;
        }
        void relayout()
        {
            QFontMetrics fm( monoFont() ), tm( titleFont() );
            m_nameW = m_valW = 0;
            for( const InspectRow& r : m_rows ){
                m_nameW = qMax( m_nameW, fm.horizontalAdvance( r.name ) );
                m_valW  = qMax( m_valW,  fm.horizontalAdvance( r.value ) );
            }
            int w = qMax( tm.horizontalAdvance( m_title ), m_nameW+gap+m_valW );
            int h = tm.height()+2+m_rows.size()*fm.height();
            if( m_rows.isEmpty() ) h += fm.height();
            if( !m_traces.isEmpty() )
            {
                w = qMax( w, scopeW );
                h += 6+scopeH+2+fm.height()*m_traces.size();
            }
            resize( w+2*pad+shadow, h+2*pad+shadow );
        }
        QFont monoFont()  { QFont f( AppFonts::mono() ); f.setPixelSize( 11 ); return f; }
        QFont titleFont() { QFont f( AppFonts::sans() ); f.setPixelSize( 12 ); f.setBold( true ); return f; }

        static constexpr int pad = 7, gap = 14, scopeW = 200, scopeH = 64, shadow = 3;
        static constexpr int traceInset = 3;    // A trace's min / max are this far from the screen's edges
    public:
        // Margin above and below a trace's range, as a fraction of it, to the screen's edges
        static constexpr double screenMargin = (double)traceInset/( scopeH-2*traceInset );
    private:

        QString m_title;
        QList<InspectRow> m_rows;
        int m_nameW = 0, m_valW = 0;

        QList<Trace> m_traces;
        QString m_mode;           // "2/5" while ⌥Tab traces one row alone
        bool m_trig = false, m_paused = false;
        double m_freq = NAN;      // From the trigger's rising edges (NaN: fewer than two)
        double m_level = NAN;     // Trigger level (of the m_levelKind trace)
        char   m_levelKind = 'V';
        bool   m_levelManual = false;
        bool   m_levelLine = false;   // Dashed line: only while it is being changed
        std::vector<InspectSampler::Sample> m_s;
        uint64_t m_t0 = 0, m_span = 1, m_now = 0;
};

static QColor mixColor( QColor a, QColor b, double f )
{
    return QColor::fromRgbF( a.redF()*(1-f)+b.redF()*f, a.greenF()*(1-f)+b.greenF()*f, a.blueF()*(1-f)+b.blueF()*f );
}
static QColor traceColor( char kind )   // V yellow, I cyan, made readable on the screen
{
    return Theme::screenTrace( kind == 'V' ? QColor( 255, 214, 0 ) : QColor( 0, 190, 255 ) );
}

static QString siStr( double v, QString unit );
static double channelValue( const InspectChannel& c );

void InspectPopup::paintEvent( QPaintEvent* )
{
    QPainter p( this );
    p.setRenderHint( QPainter::Antialiasing, true );

    QColor canvas = Theme::canvas();
    bool light = canvas.lightness() >= 128;
    double op = Inspector::opacity()/100.0;
    // A surface that stands out from the canvas (a panel of the theme), seen through at `op`
    QColor bg = mixColor( canvas, light ? QColor( 40, 50, 70 ) : QColor( 200, 210, 230 ), light ? 0.16 : 0.30 );
    bg.setAlphaF( op );
    QColor fg = light ? QColor( 20, 20, 20 ) : QColor( 240, 240, 240 );
    QColor border = Theme::line();
    border.setAlphaF( 0.85 );

    QRectF box = QRectF( rect() ).adjusted( 0.5, 0.5, -shadow-0.5, -shadow-0.5 );
    QPainterPath boxPath;
    boxPath.addRoundedRect( box, 6, 6 );
    QPainterPath outside;
    outside.addRect( QRectF( rect() ) );
    p.save();                                             // Soft shadow, down right, not under the surface
    p.setClipPath( outside.subtracted( boxPath ) );
    p.setPen( Qt::NoPen );
    for( int k=shadow; k>0; --k ){
        p.setBrush( QColor( 0, 0, 0, light ? 18 : 45 ) );
        p.drawRoundedRect( box.translated( k, k ), 6, 6 );
    }
    p.restore();
    p.setPen( QPen( border, 1 ) );
    p.setBrush( bg );
    p.drawPath( boxPath );

    QFontMetrics tm( titleFont() ), fm( monoFont() );
    int x = pad, y = pad;
    p.setFont( titleFont() );
    p.setPen( fg );
    p.drawText( x, y+tm.ascent(), m_title );
    y += tm.height()+2;

    p.setFont( monoFont() );
    for( const InspectRow& r : m_rows )
    {
        bool traced = false;                              // Its colour: the legend
        for( const Trace& tr : m_traces ) if( tr.name == r.name ) traced = true;
        p.setPen( traced ? traceColor( r.kind ) : fg );
        p.drawText( x, y+fm.ascent(), r.name );
        p.setPen( fg );
        p.drawText( width()-shadow-pad-fm.horizontalAdvance( r.value ), y+fm.ascent(), r.value );
        y += fm.height();
    }
    if( m_rows.isEmpty() ){
        p.setPen( fg );
        p.drawText( x, y+fm.ascent(), tr("nothing selected to show") );
        y += fm.height();
    }
    if( m_traces.isEmpty() ) return;

    y += 6;                                               // The mini scope
    QRectF sr( x, y, width()-shadow-2*pad, scopeH );
    QColor sbg = Theme::screenBg();
    sbg.setAlphaF( qMin( 1.0, op+0.25 ) );               // The screen a little more opaque than the popup
    p.setPen( Qt::NoPen );
    p.setBrush( sbg );
    p.drawRoundedRect( sr, 3, 3 );
    QColor grid = Theme::lightScreens() ? QColor( 0, 0, 0, 40 ) : QColor( 255, 255, 255, 40 );
    p.setPen( QPen( grid, 1, Qt::DotLine ) );
    for( int k=1; k<4; ++k ){ double gx = sr.left()+sr.width()*k/4;  p.drawLine( QPointF( gx, sr.top()+1 ), QPointF( gx, sr.bottom()-1 ) ); }
    for( int k=1; k<2; ++k ){ double gy = sr.top()+sr.height()*k/2;  p.drawLine( QPointF( sr.left()+1, gy ), QPointF( sr.right()-1, gy ) ); }

    double end = (double)m_t0+(double)m_span;
    auto xOf = [&]( uint64_t t ){ return sr.left()+sr.width()*( (double)t-(double)m_t0 )/(double)m_span; };
    QStringList legends;
    for( int ti=0; ti<m_traces.size(); ++ti )
    {
        const Trace& trc = m_traces[ti];
        char kind = trc.kind;
        int ch = trc.ch;
        double lo = INFINITY, hi = -INFINITY;
        for( const auto& s : m_s ){ double v = s.val[ch]; lo = qMin( lo, v ); hi = qMax( hi, v ); }
        QString name = trc.name;
        QString unit = kind == 'V' ? "V" : "A";
        if( m_s.empty() ){ legends << name+"  —"; continue; }
        double range = hi-lo;
        bool flat = range <= 1e-9*qMax( std::fabs( hi ), std::fabs( lo ) ) || range < 1e-15;
        auto yOf = [&]( double v ){
            if( flat ) return sr.top()+sr.height()*( m_traces.size() > 1 ? 0.35+0.3*ti : 0.5 );   // Flat ones apart
            return sr.bottom()-traceInset-( sr.height()-2*traceInset )*( v-lo )/range; };
        QPainterPath path;
        bool first = true;
        double lastV = 0;
        for( const auto& s : m_s )
        {
            if( (double)s.t > end ) break;
            double v = s.val[ch];
            QPointF pt( xOf( s.t ), yOf( v ) );
            if( first ){ path.moveTo( QPointF( sr.left(), pt.y() ) ); path.lineTo( pt ); first = false; }   // Held from the left edge
            else path.lineTo( pt );
            lastV = v;
        }
        if( !first )
        {
            double xe = qMin( sr.right(), xOf( qMin( (double)m_now, end ) > 0 ? (uint64_t)qMin( (double)m_now, end ) : 0 ) );
            path.lineTo( QPointF( xe, yOf( lastV ) ) );   // Held up to now
        }
        p.save();
        p.setClipRect( sr );
        p.setPen( QPen( traceColor( kind ), 1.4 ) );
        p.setBrush( Qt::NoBrush );
        p.drawPath( path );
        if( m_levelLine && ti == 0 && std::isfinite( m_level ) && !flat )   // ⌥↑ / ⌥↓: for 1 s (the trigger trace)
        {
            double ly = qBound( sr.top()+1, yOf( m_level ), sr.bottom()-1 );
            QColor lc = traceColor( kind ); lc.setAlphaF( 0.9 );
            p.setPen( QPen( lc, 1, Qt::DashLine ) );
            p.drawLine( QPointF( sr.left(), ly ), QPointF( sr.right(), ly ) );
        }
        p.restore();
        legends << ( flat ? name+"  "+siStr( hi, unit ) : name+"  "+siStr( lo, unit )+" … "+siStr( hi, unit ) );
    }
    p.setFont( monoFont() );                              // Top right, over the traces: span, frequency, level
    QColor sc = fg; sc.setAlphaF( 0.85 );
    p.setPen( sc );
    QStringList corner;
    corner << siStr( (double)m_span*1e-12, "s" )+( m_trig ? " ⌁" : "" );   // ⌁: triggered
    corner << ( std::isfinite( m_freq ) ? siStr( m_freq, "Hz" ) : "— Hz" );
    if( std::isfinite( m_level ) )
        corner << ( m_levelManual ? "T " : "T≈" )+siStr( m_level, m_levelKind == 'V' ? "V" : "A" );   // ≈: automatic (the middle)
    for( int n=0; n<corner.size(); ++n )
        p.drawText( QPointF( sr.right()-3-fm.horizontalAdvance( corner[n] ), sr.top()+2+n*fm.height()+fm.ascent() ), corner[n] );
    QStringList left;                                     // Top left: ⌥Tab position, Space: frozen
    if( !m_mode.isEmpty() ) left << m_mode;
    if( m_paused ) left << "❚❚ "+tr("paused");
    p.setPen( fg );
    if( !left.isEmpty() ) p.drawText( QPointF( sr.left()+4, sr.top()+2+fm.ascent() ), left.join("  ") );

    y = (int)sr.bottom()+2;
    for( int k=0; k<m_traces.size(); ++k )
    {
        p.setPen( traceColor( m_traces[k].kind ) );
        p.drawText( x, y+fm.ascent(), legends.value( k ) );
        y += fm.height();
    }
}

//--- Inspector --------------------------------------------------------------

Inspector* Inspector::self()
{
    static Inspector* s = new Inspector();
    return s;
}

Inspector::Inspector() {}

bool Inspector::supports( Component* comp )
{
    // Basic parts with 2 or 3 terminals (first phase). More values (temperature, state)
    // and more parts come later: the popup is built from rows()
    static const QSet<QString> types = {
        "Resistor", "Potentiometer", "VarResistor", "LDR", "Thermistor", "RTD", "Strain", "Varistor",
        "Capacitor", "elCapacitor", "Inductor", "Crystal",
        "Diode", "Zener", "Led", "Diac", "Photodiode", "Lamp", "Fuse",
        "BJT", "Mosfet", "Jfet", "JFET", "Phototransistor", "SCR", "Triac", "UJT", "PUT",
    };
    if( !comp || !types.contains( comp->itemType() ) ) return false;
    size_t n = comp->getPins().size();
    return n == 2 || n == 3;
}

int Inspector::m_opacity = -1;

int Inspector::opacity()
{
    if( m_opacity < 0 ){
        m_opacity = MainWindow::self()->settings()->value("Circuit/inspectOpacity", 90 ).toInt();
        if( m_opacity < 10 || m_opacity > 100 ) m_opacity = 90;
    }
    return m_opacity;
}

void Inspector::setOpacity( int pct )
{
    m_opacity = qBound( 10, pct, 100 );
    MainWindow::self()->settings()->setValue("Circuit/inspectOpacity", m_opacity );
    if( self()->m_popup ) self()->m_popup->update();
}

static QObject* makeKeyFilter();

void Inspector::attach()
{
    static QObject* filter = nullptr;
    if( !filter ){ filter = makeKeyFilter(); qApp->installEventFilter( filter ); }
    if( Simulator::self() ) Simulator::self()->addToUpdateList( this ); // No-op if listed
    m_lastTime = 0;
    m_frameSpan = 0;
}

void Inspector::stopScope()
{
    if( Simulator::self() && Simulator::self()->inspectWatch() == &m_sampler )
        Simulator::self()->setInspectWatch( nullptr );
    m_sampler.stop();
    m_scoped.clear();
    m_samples.clear();
}

void Inspector::showOnWire( Connector* con, bool scope )
{
    m_forced = nullptr;
    m_forcedWire = con;
    m_forcedScope = con && scope;
    clear();
    if( con ) poll();
}

void Inspector::showOn( Component* comp, bool scope )
{
    m_forcedWire = nullptr;
    m_forced = comp;
    m_forcedScope = comp && scope;
    clear();
    if( comp ) poll();
}

bool Inspector::scopeShown() { return m_popup && m_popup->isVisible() && hasTarget() && m_popup->hasScope(); }

bool Inspector::popupShown() { return m_popup && m_popup->isVisible() && hasTarget(); }

void Inspector::keyPress( QKeyEvent* k )
{
    int key = k->key();
    if( key == Qt::Key_Space ){ if( !k->isAutoRepeat() ) toggleFreeze(); return; }
    if( key == Qt::Key_Left || key == Qt::Key_Right )    // ⌥← / ⌥→: the simulation speed, a preset down / up
    {
        CircuitWidget::self()->stepSpeed( key == Qt::Key_Right ? 1 : -1 );
        return;
    }
    if( ( key == Qt::Key_Tab || key == Qt::Key_Backtab ) && m_wire )   // ⌥Tab over a wire: the next voltage reference
    {
        QList<Component*> list = refRails();
        list.prepend( nullptr );                          // Ground first
        int i = list.indexOf( refRail() );
        bool back = key == Qt::Key_Backtab || ( k->modifiers() & Qt::ShiftModifier );
        i = ( i+( back ? -1 : 1 )+list.size() ) % list.size();
        setRefRail( list[i] );
        return;
    }
    if( key == Qt::Key_Tab || key == Qt::Key_Backtab )   // ⌥Tab: one shown value at a time, then the configured traces
    {
        if( !m_target ) return;
        int n = rows( m_target ).size();
        if( !n ) return;
        bool back = key == Qt::Key_Backtab || ( k->modifiers() & Qt::ShiftModifier );
        if( back ) m_single = ( m_single < 0 ) ? n-1 : m_single-1;
        else       m_single = ( m_single+1 >= n ) ? -1 : m_single+1;
        m_frozen = false;
        return;
    }
    if( !scopeShown() ) return;
    QString id = m_uid+":"+m_trigName;
    if( key == Qt::Key_Backspace || key == Qt::Key_Delete )   // ⌥⌫: the level back to automatic
    {
        m_levels.remove( id );
        m_levelClock.start();
        return;
    }
    if( key != Qt::Key_Up && key != Qt::Key_Down ) return;
    double range = m_rangeHi-m_rangeLo;
    if( !( range > 0 ) || !std::isfinite( range ) ) return;
    double step = range*( ( k->modifiers() & Qt::ShiftModifier ) ? 0.10 : 0.02 );
    double level = m_levels.contains( id ) ? m_levels.value( id ) : ( m_rangeLo+m_rangeHi )/2;
    level += ( key == Qt::Key_Up ) ? step : -step;
    m_levels[id] = qBound( m_rangeLo, level, m_rangeHi );   // Never outside the screen's vertical range
    m_levelClock.start();                               // The dashed line: 1 s from now
}

bool Inspector::toggleFreeze()
{
    if( !m_popup || !m_popup->isVisible() || !hasTarget() || !m_popup->hasScope() ) return false;
    m_frozen = !m_frozen;
    m_popup->setPaused( m_frozen );
    return true;
}

// Space while a popup with a mini scope is up: freeze / resume it (not the simulation's play / pause)
class InspectKeyFilter : public QObject
{
    public:
        InspectKeyFilter( QObject* parent ) : QObject( parent ) {}
        bool eventFilter( QObject* o, QEvent* e ) override
        {
            if( e->type() == QEvent::KeyPress || e->type() == QEvent::ShortcutOverride )
            {
                QKeyEvent* k = static_cast<QKeyEvent*>( e );
                int key = k->key();
                bool modKey = key == Qt::Key_Alt || key == Qt::Key_Shift || key == Qt::Key_Control || key == Qt::Key_Meta;
                Inspector* in = Inspector::self();
                // While a popup is up it has the keys: every ⌥ + key, and Space (not ⌘ / ⌃ shortcuts)
                if( !modKey && in->popupShown() && !( k->modifiers() & ( Qt::ControlModifier | Qt::MetaModifier ) )
                 && ( ( k->modifiers() & Qt::AltModifier ) || key == Qt::Key_Space ) )
                {
                    if( e->type() == QEvent::KeyPress ) in->keyPress( k );
                    e->accept();
                    return true;
                }
            }
            return QObject::eventFilter( o, e );
        }
};

static QObject* makeKeyFilter() { return new InspectKeyFilter( qApp ); }

void Inspector::clear()
{
    m_frozen = false;
    stopScope();
    m_target = nullptr;
    m_wire = nullptr;
    m_wireLine = nullptr;
    if( m_popup ) m_popup->hide();
    setCursorMode( curNone );
}

//--- Pointer --------------------------------------------------------------

static QCursor eyeCursor()
{
    const int s = 20;
    const qreal dpr = 2;
    QPixmap pm( s*dpr, s*dpr );
    pm.setDevicePixelRatio( dpr );
    pm.fill( Qt::transparent );
    QPainter p( &pm );
    p.setRenderHint( QPainter::Antialiasing, true );

    QPainterPath eye;                         // Almond: two arcs from corner to corner, black and white
    eye.moveTo( 2, 10 );
    eye.quadTo( 10, 2, 18, 10 );
    eye.quadTo( 10, 18, 2, 10 );
    p.setPen( QPen( Qt::white, 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin ) );  // Halo: seen on any background
    p.setBrush( Qt::white );
    p.drawPath( eye );
    p.setPen( QPen( Qt::black, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin ) );
    p.drawPath( eye );
    p.setPen( Qt::NoPen );
    p.setBrush( Qt::black );                  // Iris and pupil
    p.drawEllipse( QPointF( 10, 10 ), 3.4, 3.4 );
    p.setBrush( Qt::white );                  // Glint
    p.drawEllipse( QPointF( 11.1, 8.9 ), 0.9, 0.9 );
    p.end();
    return QCursor( pm, s/2, s/2 );
}

void Inspector::setCursorMode( cursor_t m )
{
    if( m == m_cursor ) return;
    // An application override cursor: the items' own cursors (pins, wires) and the view's
    // drag modes can't take it back while ⌥ is held
    if( m == curNone ) QApplication::restoreOverrideCursor();
    else{
        static QCursor eye = eyeCursor();
        QCursor c = ( m == curEye ) ? eye : QCursor( Qt::BlankCursor );
        if( m_cursor == curNone ) QApplication::setOverrideCursor( c );
        else                      QApplication::changeOverrideCursor( c );
    }
    m_cursor = m;
}

void Inspector::itemAt( QPoint pos, Component*& comp, ConnectorLine*& line )
{
    comp = nullptr; line = nullptr;
    CircuitView* view = CircuitView::self();
    for( QGraphicsItem* it : view->items( pos ) )
    {
        if( it->type() == ConnectorLine::Type )           // A wire's segment (not a bus)
        {
            ConnectorLine* l = static_cast<ConnectorLine*>( it );
            Connector* con = l->connector();
            if( con && l->isVisible() && con->startPin() && !con->startPin()->isBus() ){ line = l; return; }
            continue;
        }
        while( it->parentItem() ) it = it->parentItem();
        if( it->type() != QGraphicsItem::UserType+1 ) continue;   // Nodes are parts too; badges
        Component* c = qgraphicsitem_cast<Component*>( it );
        if( c && c->isVisible() ){ comp = c; return; }
    }
}

void Inspector::newTarget( QString title )
{
    m_frozen = false;
    m_single = -1;
    stopScope();
    CircuitView* view = CircuitView::self();
    if( !m_popup ) m_popup = new InspectPopup( view->viewport() );
    else if( m_popup->parentWidget() != view->viewport() ) m_popup->setParent( view->viewport() );
    m_popup->noScope();
    m_popup->setRows( title, {} );
    m_popup->show();
    m_popup->raise();
}

static int lineDir( ConnectorLine* l )   // Segment p1 → p2: +1 right / down, -1 left / up
{
    if( !l ) return 1;
    bool horiz = std::abs( l->dx() ) >= std::abs( l->dy() );
    int d = horiz ? l->dx() : l->dy();
    return d < 0 ? -1 : 1;
}
static bool lineHoriz( ConnectorLine* l ) { return !l || std::abs( l->dx() ) >= std::abs( l->dy() ); }

void Inspector::poll( bool altHint )
{
    CircuitView* view = CircuitView::self();
    Simulator* sim = Simulator::self();
    if( m_forcedWire )                              // CLI inspect <wire> --show
    {
        Connector* con = m_forcedWire;
        if( !view || !sim || !sim->isRunning() || !Circuit::self()->conList()->contains( con ) || con->lineList()->isEmpty() ){
            m_forcedWire = nullptr; clear(); return;
        }
        ConnectorLine* l = con->lineList()->first();
        m_pos = view->mapFromScene( l->scenePos()+QPointF( l->dx()/2.0, l->dy()/2.0 ) );
        if( m_wire != con ){
            m_target = nullptr;
            m_wire = con; m_wireLine = l;
            newTarget( tr("Wire") );
        }
        placePopup();
        return;
    }
    if( m_forced )                                  // CLI inspect --show
    {
        if( !view || !sim || !sim->isRunning() || !Circuit::self()->compList()->contains( m_forced ) ){
            m_forced = nullptr; clear(); return;
        }
        m_pos = view->mapFromScene( m_forced->sceneBoundingRect().center() );
        if( m_forced != m_target ){
            m_wire = nullptr; m_wireLine = nullptr;
            m_target = m_forced;
            newTarget( m_forced->idLabel() );
        }
        placePopup();
        return;
    }
    bool on = view && sim && sim->isRunning() && QApplication::activeWindow()
           && ( altHint || ( QGuiApplication::queryKeyboardModifiers() & Qt::AltModifier ) )
           && QGuiApplication::mouseButtons() == Qt::NoButton
           && !QApplication::activeModalWidget() && !QApplication::activePopupWidget();
    QPoint pos;
    if( on ){
        pos = view->viewport()->mapFromGlobal( QCursor::pos() );
        on = view->viewport()->rect().contains( pos ) && view->viewport()->isVisible();
    }
    if( !on ){ clear(); return; }

    Component* c;
    ConnectorLine* line;
    itemAt( pos, c, line );
    if( c && !( supports( c ) && c->inspectOn() ) ) c = nullptr;

    if( line )                          // A wire: its voltage and current
    {
        m_pos = pos;
        setCursorMode( curBlank );
        Connector* con = line->connector();
        bool same = m_wire == con && m_wireLine
                 && lineHoriz( m_wireLine ) == lineHoriz( line ) && lineDir( m_wireLine ) == lineDir( line );
        if( !same ){                    // Another wire, or the current's direction changes: start over
            m_target = nullptr;
            m_wire = con;
            newTarget( tr("Wire") );
        }
        m_wireLine = line;
        placePopup();
        return;
    }
    if( !c ){
        stopScope();
        m_target = nullptr;
        m_wire = nullptr;
        m_wireLine = nullptr;
        if( m_popup ) m_popup->hide();
        setCursorMode( curEye );
        return;
    }
    m_pos = pos;
    setCursorMode( curBlank );
    if( c != m_target )                 // New part: its values at the next frame (worker idle)
    {
        m_wire = nullptr; m_wireLine = nullptr;
        m_target = c;
        newTarget( c->idLabel() );
    }
    placePopup();
}

void Inspector::placePopup()
{
    if( !m_popup || !m_popup->isVisible() ) return;
    QRect vr = m_popup->parentWidget()->rect();
    QSize sz = m_popup->size();
    // Its corner where the pointer was: the popup stands in for it
    int x = m_pos.x()+2, y = m_pos.y()+2;
    if( x+sz.width()  > vr.right()  ) x = m_pos.x()-2-sz.width();
    if( y+sz.height() > vr.bottom() ) y = m_pos.y()-2-sz.height();
    x = qMin( x, vr.right()-sz.width() );               // Kept inside the view (CLI --show on a part at its edge)
    y = qMin( y, vr.bottom()-sz.height() );
    m_popup->move( qMax( 0, x ), qMax( 0, y ) );
}

//--- Values ---------------------------------------------------------------

static QString siStr( double v, QString unit )
{
    if( !std::isfinite( v ) ) return "—";
    static const struct { double f; const char* p; } m[] = {
        { 1e9,"G" }, { 1e6,"M" }, { 1e3,"k" }, { 1,"" }, { 1e-3,"m" }, { 1e-6,"µ" }, { 1e-9,"n" }, { 1e-12,"p" } };
    double a = std::fabs( v );
    if( a < 1e-15 ) return "0 "+unit;
    for( auto& e : m )
        if( a >= e.f*0.9995 || e.f == 1e-12 )
            return QString::number( v/e.f, 'f', ( a/e.f >= 100 ) ? 1 : ( a/e.f >= 10 ) ? 2 : 3 )+" "+QString( e.p )+unit;
    return QString::number( v )+" "+unit;
}

// Voltages shown for a 3-terminal part: the usual pairs (tags as Triggers::pinTag gives them)
static QList<QPair<QString,QString>> voltPairs( QString type )
{
    static const QHash<QString, QList<QPair<QString,QString>>> pairs = {
        { "BJT",    { {"B","E"}, {"C","E"} } },
        { "Phototransistor", { {"B","E"}, {"C","E"} } },
        { "Mosfet", { {"G","S"}, {"D","S"} } },
        { "Jfet",   { {"G","S"}, {"D","S"} } },
        { "JFET",   { {"G","S"}, {"D","S"} } },
        { "SCR",    { {"A","K"}, {"G","K"} } },
        { "Triac",  { {"MT2","MT1"}, {"G","MT1"} } },
        { "UJT",    { {"E","B1"}, {"B2","B1"} } },
        { "PUT",    { {"A","K"}, {"G","K"} } },
    };
    return pairs.value( type );
}

// The mini scope's channel of a 3-terminal part: main voltage a → b and the current into a
static QStringList mainChannel( QString type )
{
    static const QHash<QString, QStringList> main = {
        { "BJT", {"C","E"} }, { "Phototransistor", {"C","E"} },
        { "Mosfet", {"D","S"} }, { "Jfet", {"D","S"} }, { "JFET", {"D","S"} },
        { "SCR", {"A","K"} }, { "Triac", {"MT2","MT1"} }, { "UJT", {"E","B1"} }, { "PUT", {"A","K"} },
    };
    return main.value( type );
}

static QStringList pinTags( Component* comp )
{
    QStringList tags;
    for( Pin* p : comp->getPins() ) tags << Triggers::pinTag( comp, p );
    return tags;
}

static QString vName( const QStringList& tags, int a, int b )
{
    return ( tags.size() == 2 && tags[0] == "1" ) ? "V" : "V "+tags[a]+"→"+tags[b];
}
static QString iName( const QStringList& tags, int i )
{
    if( tags.size() == 2 ) return tags[0] == "1" ? "I" : "I "+tags[0]+"→"+tags[1];   // Through the part
    return "I "+tags[i]+" in";
}

void Inspector::scopePins( Component* comp, Pin*& a, Pin*& b, Pin*& i )
{
    std::vector<Pin*> pins = comp->getPins();
    QStringList tags = pinTags( comp );
    int ia = 0, ib = 1;
    QStringList m = mainChannel( comp->itemType() );
    if( pins.size() == 3 && m.size() == 2 && tags.contains( m[0] ) && tags.contains( m[1] ) ){
        ia = tags.indexOf( m[0] ); ib = tags.indexOf( m[1] );
    }
    a = pins[ia]; b = pins[ib]; i = pins[ia];
}

QString Inspector::scopeName( Component* comp, char kind )
{
    std::vector<Pin*> pins = comp->getPins();
    QStringList tags = pinTags( comp );
    Pin *a, *b, *i;
    scopePins( comp, a, b, i );
    int ia = std::find( pins.begin(), pins.end(), a )-pins.begin();
    int ib = std::find( pins.begin(), pins.end(), b )-pins.begin();
    return kind == 'V' ? vName( tags, ia, ib ) : iName( tags, ia );
}

QList<InspectChannel> Inspector::channels( Component* comp )
{
    QList<InspectChannel> out;
    std::vector<Pin*> pins = comp->getPins();
    int n = (int)pins.size();
    QStringList tags = pinTags( comp );

    QList<QPair<int,int>> idx;
    if( n == 2 ) idx = { {0,1} };
    else {
        for( auto& pr : voltPairs( comp->itemType() ) ){
            int a = tags.indexOf( pr.first ), b = tags.indexOf( pr.second );
            if( a >= 0 && b >= 0 ) idx.append({ a, b });
        }
        if( idx.isEmpty() ) idx = { {0,1}, {1,2}, {0,2} };
    }
    for( auto& ab : idx ) out.append({ vName( tags, ab.first, ab.second ), 'V', pins[ab.first], pins[ab.second] });
    if( n == 2 ) out.append({ iName( tags, 0 ), 'I', pins[0], nullptr });   // Through the part
    else for( int i=0; i<n; ++i ) out.append({ iName( tags, i ), 'I', pins[i], nullptr });
    return out;
}

QList<InspectRow> Inspector::rows( Component* comp )
{
    QList<InspectRow> out;
    for( const InspectChannel& c : channels( comp ) )
    {
        if( ( c.kind == 'V' && !comp->inspectV() ) || ( c.kind == 'I' && !comp->inspectI() ) ) continue;
        double v = channelValue( c );
        out.append({ c.name, siStr( v, c.kind == 'V' ? "V" : "A" ), c.kind });
    }
    return out;
}

QString Inspector::readout( Component* comp )
{
    QString h = "<b>"+comp->idLabel().toHtmlEscaped()+"</b>";
    QString r;
    for( const InspectRow& row : rows( comp ) )
        r += "<tr><td>"+row.name.toHtmlEscaped()+"</td><td align=right>&nbsp;&nbsp;"+row.value+"</td></tr>";
    if( r.isEmpty() ) return h+"<br><i>nothing selected to show</i>";
    return h+"<table cellspacing=0 cellpadding=0>"+r+"</table>";
}

//--- Wires ----------------------------------------------------------------

QList<Component*> Inspector::refRails()
{
    QList<Component*> out;
    for( Component* c : *Circuit::self()->compList() ) if( c->itemType() == "Rail" ) out.append( c );
    std::sort( out.begin(), out.end(), []( Component* a, Component* b ){
        return QString::localeAwareCompare( refName( a ), refName( b ) ) < 0; } );
    return out;
}

Component* Inspector::refRail()
{
    if( m_refUid.isEmpty() ) return nullptr;
    for( Component* c : refRails() ) if( c->getUid() == m_refUid ) return c;
    return nullptr;                                    // Deleted: ground
}

void Inspector::setRefRail( Component* rail )
{
    QString uid = rail ? rail->getUid() : QString();
    if( uid == m_refUid ) return;
    m_refUid = uid;
    m_frozen = false;
    stopScope();                                       // The voltage trace changes: new samples
}

QString Inspector::refName( Component* rail )
{
    if( !rail ) return "GND";
    QString l = rail->idLabel().trimmed();
    return l.isEmpty() ? rail->getUid() : l;
}

static Pin* wirePin( Connector* con )                  // A pin of the wire's net
{
    Pin* p = con->startPin();
    if( p && p->isConnected() ) return p;
    Pin* e = con->endPin();
    return ( e && e->isConnected() ) ? e : p;
}

QList<InspectChannel> Inspector::wireChannels( Connector* con, ConnectorLine* line, Component* ref )
{
    if( !line && !con->lineList()->isEmpty() ) line = con->lineList()->first();
    Pin* rp = ref ? ref->getPins().at( 0 ) : nullptr;
    QList<InspectChannel> out;
    out.append({ "V →"+refName( ref ), 'V', wirePin( con ), rp, {} });
    // Positive along the segment to the right or down: lines run start → end, as flowCurrent
    int dir = lineDir( line );
    QVector<QPair<Pin*,double>> w;
    for( const auto& pw : CurrentFlow::self()->weights( con ) ) w.append({ pw.first, dir*pw.second });
    out.append({ lineHoriz( line ) ? "I →" : "I ↓", 'I', nullptr, nullptr, w });
    return out;
}

static double channelValue( const InspectChannel& c )   // NaN: not connected
{
    if( c.kind == 'V' ){
        if( !c.a || !c.a->isConnected() || ( c.b && !c.b->isConnected() ) ) return NAN;
        return c.a->getVoltage()-( c.b ? c.b->getVoltage() : 0 );
    }
    if( !c.a ){                                        // A wire: 0 when it closes a loop of wires
        double sum = 0;
        for( const auto& pw : c.w ) if( pw.first->isConnected() ) sum += pw.second*pw.first->getCurrent();
        return sum;
    }
    return c.a->isConnected() ? c.a->getCurrent() : NAN;
}

QList<InspectRow> Inspector::wireRows( Connector* con, ConnectorLine* line, Component* ref )
{
    QList<InspectRow> out;
    for( const InspectChannel& c : wireChannels( con, line, ref ) )
        out.append({ c.name, siStr( channelValue( c ), c.kind == 'V' ? "V" : "A" ), c.kind });
    return out;
}

QString Inspector::wireReadout( Connector* con, ConnectorLine* line, Component* ref )
{
    QString r;
    for( const InspectRow& row : wireRows( con, line, ref ) )
        r += "<tr><td>"+row.name.toHtmlEscaped()+"</td><td align=right>&nbsp;&nbsp;"+row.value+"</td></tr>";
    return "<b>"+tr("Wire")+"</b><table cellspacing=0 cellpadding=0>"+r+"</table>";
}

int64_t Inspector::parseSpan( QString s )
{
    s = s.trimmed().toLower();
    if( s.isEmpty() || s == "auto" ) return 0;
    static const QRegularExpression re("^([0-9]*\\.?[0-9]+(?:e[-+]?[0-9]+)?)\\s*(s|ms|m|us|u|µs|µ|ns|n|ps|p)?$");
    QRegularExpressionMatch m = re.match( s );
    if( !m.hasMatch() ) return -1;
    double v = m.captured( 1 ).toDouble();
    QString u = m.captured( 2 );
    double f = 1e12;                                   // Seconds
    if     ( u.startsWith("m") ) f = 1e9;
    else if( u.startsWith("u") || u.startsWith("µ") ) f = 1e6;
    else if( u.startsWith("n") ) f = 1e3;
    else if( u.startsWith("p") ) f = 1;
    double ps = v*f;
    if( ps < 1e3 || ps > 1e15 ) return -1;             // 1 ns .. 1000 s
    return (int64_t)ps;
}

void Inspector::updateStep()
{
    if( m_cursor == curNone && !m_forced && !m_forcedWire && !( QGuiApplication::queryKeyboardModifiers() & Qt::AltModifier ) )
        return;                                   // The common case: one modifier test per frame
    poll();                                       // ⌥ pressed or released without a key event to the canvas
    if( !hasTarget() ) return;
    if( m_target && !Circuit::self()->compList()->contains( m_target ) ){ clear(); return; }   // Deleted
    if( m_wire && ( !Circuit::self()->conList()->contains( m_wire )
                 || !m_wire->lineList()->contains( m_wireLine ) ) ){ clear(); return; }

    Simulator* sim = Simulator::self();
    uint64_t now = sim->circTime();
    if( m_lastTime && now > m_lastTime )          // Simulated time per frame (auto span)
    {
        double d = (double)( now-m_lastTime );
        m_frameSpan = m_frameSpan > 0 ? m_frameSpan*0.8+d*0.2 : d;
    }
    m_lastTime = now;

    // ⌥⇧: the mini scope even where the Inspect tab leaves it off, with a trace for each value
    // the tab shows (Show voltage / Show current). A wire has no tab: its scope only with ⌥⇧
    bool shift = ( m_forced || m_forcedWire ) ? m_forcedScope : (bool)( QGuiApplication::queryKeyboardModifiers() & Qt::ShiftModifier );
    bool vScope, iScope;
    QList<InspectChannel> chans;
    QList<InspectRow> shownRows;
    QString title, vn, in, spanStr, scopeKey;
    if( m_target ){
        vScope = m_target->inspectVScope(); iScope = m_target->inspectIScope();
        if( shift ){ vScope = m_target->inspectV(); iScope = m_target->inspectI(); }
        chans = channels( m_target );
        shownRows = rows( m_target );
        title = m_target->idLabel();
        vn = scopeName( m_target, 'V' ); in = scopeName( m_target, 'I' );
        spanStr = m_target->inspectSpan();
        m_uid = m_target->getUid();
        scopeKey = m_uid;
    }else{
        vScope = iScope = shift;
        Component* ref = refRail();
        chans = wireChannels( m_wire, m_wireLine, ref );
        shownRows = wireRows( m_wire, m_wireLine, ref );
        title = tr("Wire");
        vn = chans[0].name; in = chans[1].name;
        m_uid = m_wire->getUid();
        scopeKey = m_uid+":"+in+":"+QString::number( lineDir( m_wireLine ) )+":"+vn;
    }
    QList<InspectPopup::Trace> traces;
    QString mode;
    if( m_single >= shownRows.size() ) m_single = -1;   // Show flags changed
    if( m_single >= 0 )                                 // ⌥Tab: this shown row alone
    {
        for( int c=0; c<chans.size(); ++c )
            if( chans[c].name == shownRows[m_single].name ) traces.append({ chans[c].name, chans[c].kind, c });
        mode = QString("%1/%2").arg( m_single+1 ).arg( shownRows.size() );
    }else{                                              // Configured (or ⌥⇧): the main V and I
        for( int c=0; c<chans.size(); ++c ){
            if( vScope && chans[c].name == vn ) traces.append({ vn, 'V', c });
            if( iScope && chans[c].name == in ) traces.append({ in, 'I', c });
        }
        std::stable_sort( traces.begin(), traces.end(), []( const InspectPopup::Trace& a, const InspectPopup::Trace& b ){ return a.kind == 'V' && b.kind != 'V'; } );
    }

    if( !traces.isEmpty() )
    {
        int64_t fixed = parseSpan( spanStr );
        bool trig = fixed > 0;
        uint64_t span = trig ? (uint64_t)fixed : (uint64_t)qMax( 1e6, m_frameSpan*40 );   // Auto: the last 40 frames (2 s)
        if( m_scoped != scopeKey )
        {
            m_sampler.setup( chans );
            m_scoped = scopeKey;
        }
        if( sim->inspectWatch() != &m_sampler ) sim->setInspectWatch( &m_sampler );   // Each run resets it
        m_sampler.setDt( span/400 );
        // A quiet circuit has no solved steps: then one sample a frame. Not otherwise: the frame's
        // end time is later than the last solve, so its values would be placed too late (jitter)
        if( !m_sampler.count() || m_sampler.lastTime()+m_frameSpan < now ) m_sampler.stepSettled();

        uint64_t back = trig ? 2*span : span;
        m_sampler.copy( now > back ? now-back : 0, m_samples );
        uint64_t t0 = now > span ? now-span : 0;
        // Rising edges through the middle (10 % hysteresis) of the first scoped trace: the trigger
        // (the latest that still fills the window) and the frequency (mean period over the buffer)
        bool found = false;
        double freq = NAN;
        double levelNow = NAN;
        bool levelManual = false;
        const int tc = traces[0].ch;                     // The trigger trace: the first
        m_trigName = traces[0].name;
        if( m_samples.size() > 2 )
        {
            double lo = INFINITY, hi = -INFINITY;
            for( auto& s : m_samples ){ double v = s.val[tc]; lo = qMin( lo, v ); hi = qMax( hi, v ); }
            double mid = ( lo+hi )/2, hys = ( hi-lo )*0.1;
            double margin = ( hi-lo )*InspectPopup::screenMargin;   // The screen's vertical scale: the trace
            m_rangeLo = lo-margin;                           // spans it less a few pixels at each end
            m_rangeHi = hi+margin;
            QString key = m_uid+":"+m_trigName;
            bool manual = m_levels.contains( key );
            if( manual ) mid = qBound( m_rangeLo, m_levels.value( key ), m_rangeHi );   // ⌥↑ / ⌥↓, kept on the screen
            levelNow = mid; levelManual = manual;
            if( hi-lo > 1e-12*qMax( 1.0, qMax( std::fabs( lo ), std::fabs( hi ) ) ) )
            {
                bool armed = false;
                int edges = 0;
                double first = 0, last = 0;
                for( size_t k=1; k<m_samples.size(); ++k )
                {
                    double v = m_samples[k].val[tc];
                    if( v < mid-hys ) armed = true;
                    else if( armed && v >= mid )
                    {
                        armed = false;
                        double vp = m_samples[k-1].val[tc];   // Where it crossed, between the samples
                        double f  = ( v > vp ) ? ( mid-vp )/( v-vp ) : 1;
                        double te = (double)m_samples[k-1].t+f*(double)( m_samples[k].t-m_samples[k-1].t );
                        if( !edges ) first = te;
                        last = te;
                        edges++;
                        if( trig && m_samples[k].t+span <= now ){ t0 = m_samples[k].t; found = true; }
                }   }
                if( edges >= 2 && last > first ) freq = ( edges-1 )*1e12/( last-first );
            }
        }
        std::vector<InspectSampler::Sample> shown;
        shown.reserve( m_samples.size() );
        for( auto& s : m_samples ) if( s.t >= t0 && s.t <= t0+span ) shown.push_back( s );
        m_popup->setLevel( levelNow, traces[0].kind, levelManual, m_levelClock.isValid() && m_levelClock.elapsed() < 1000 );
        if( m_frozen && m_popup->hasScope() ){ m_popup->setPaused( true ); }   // Space: the picture kept, sampling goes on
        else m_popup->setScope( traces, mode, shown, t0, span, now, found, freq );
    }
    else{
        if( !m_scoped.isEmpty() ) stopScope();
        m_popup->noScope();
        m_frozen = false;
    }
    if( !m_frozen ) m_popup->setPaused( false );
    m_popup->setRows( title, shownRows );         // Repaints only on a change
    placePopup();
}

//--- Inspect tab ----------------------------------------------------------

InspectTab::InspectTab( QWidget* parent, Component* comp )
          : QWidget( parent )
{
    setObjectName("Inspect");
    QString uid = comp->getUid();
    auto apply = [uid]( QString prop, QString val )
    {
        Component* c = nullptr;
        for( Component* k : *Circuit::self()->compList() ) if( k->getUid() == uid ){ c = k; break; }
        if( !c ) return;
        QString old = c->getPropStr( prop );
        if( old == val ) return;
        c->setPropStr( prop, val );
        Circuit::self()->saveCompChange( uid, prop, old );   // One undo step
    };
    auto box = [&]( QString text, QString prop ) -> QCheckBox*
    {
        QCheckBox* b = new QCheckBox( text, this );
        b->setChecked( comp->getPropStr( prop ) == "true" );
        connect( b, &QCheckBox::toggled, [apply, prop]( bool on ){ apply( prop, on ? "true" : "false" ); } );
        return b;
    };
    QVBoxLayout* lay = new QVBoxLayout( this );
    lay->setSpacing( 9 );
    QCheckBox* on = box( tr("Live inspection"), "inspectOn" );
    lay->addWidget( on );

    QWidget* gridW = new QWidget( this );
    QGridLayout* grid = new QGridLayout( gridW );
    grid->setContentsMargins( 18, 0, 0, 0 );
    grid->setHorizontalSpacing( 18 );
    grid->addWidget( new QLabel( tr("Show"), gridW ), 0, 1 );
    grid->addWidget( new QLabel( tr("Mini scope"), gridW ), 0, 2 );
    grid->addWidget( new QLabel( tr("Voltage"), gridW ), 1, 0 );
    grid->addWidget( box( "", "inspectV" ), 1, 1 );
    grid->addWidget( box( "", "inspectVScope" ), 1, 2 );
    grid->addWidget( new QLabel( tr("Current"), gridW ), 2, 0 );
    grid->addWidget( box( "", "inspectI" ), 2, 1 );
    grid->addWidget( box( "", "inspectIScope" ), 2, 2 );
    QLabel* spanL = new QLabel( tr("Scope span"), gridW );
    QLineEdit* span = new QLineEdit( comp->inspectSpan(), gridW );
    span->setPlaceholderText( tr("auto") );
    span->setToolTip( tr("Empty or auto: a rolling view of the last 2 s of the run. "
                         "A time (20ms, 500us): a window of that length, triggered on a rising edge.") );
    span->setMaximumWidth( 90 );
    connect( span, &QLineEdit::editingFinished, [span, apply]()
    {
        if( Inspector::parseSpan( span->text() ) < 0 ){ span->setStyleSheet("color: red;"); return; }
        span->setStyleSheet("");
        apply( "inspectSpan", span->text().trimmed().toLower() == "auto" ? "" : span->text().trimmed() );
    });
    grid->addWidget( spanL, 3, 0 );
    grid->addWidget( span, 3, 1, 1, 2 );
    grid->setColumnStretch( 3, 1 );
    lay->addWidget( gridW );

    QString main = Inspector::scopeName( comp, 'V' )+", "+Inspector::scopeName( comp, 'I' );
    QLabel* note = new QLabel( tr("Hold ⌥ Option over the part while the simulation runs; add ⇧ Shift for the mini scope.")
                              +"\n"+tr("Mini scope: %1.").arg( main ), this );
    note->setWordWrap( true );
    QFont f = note->font(); f.setPointSizeF( f.pointSizeF()*0.9 ); note->setFont( f );
    lay->addWidget( note );
    lay->addStretch( 1 );

    gridW->setEnabled( on->isChecked() );
    connect( on, &QCheckBox::toggled, gridW, &QWidget::setEnabled );
}
