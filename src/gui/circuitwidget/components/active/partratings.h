/***************************************************************************
 *   Copyright (C) 2026 by the SimulIDE fork contributors                  *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef PARTRATINGS_H
#define PARTRATINGS_H

#include <cmath>
#include <cstdint>

// The Ratings check's arithmetic, shared by the transistors (specs/part-ratings.md § 3,
// specs/saturation-and-fet-ratings.md § 3). A part samples |I| and its power once per converged
// step; both go through a first-order low-pass of 100 ms (the diode's IF(AV) filter: steps are
// far shorter, so no exp() per step). PEAK is held 100 ms after the last current above its limit.
class PartRatings
{
    public:
 static constexpr double TAU  = 100e9;   // ps
 static constexpr double HOLD = 100e9;   // ps

        void reset() { iNow = pNow = iAvg = pAvg = 0; lastT = peakT = 0; peaked = false; }

        // What was held since the last sample goes into the averages, then the new values
        void sample( uint64_t t, double i, double p ) { average( t ); iNow = i; pNow = p; }

        // The averages at a later time, with nothing new since the last sample (quiet circuit)
        double iAvgAt( uint64_t t ) const { return at( iNow, iAvg, t ); }
        double pAvgAt( uint64_t t ) const { return at( pNow, pAvg, t ); }

        // The PEAK latch: set while |I| (the last sample) is above the limit, held HOLD after
        bool peak( uint64_t t, double limit )
        {
            if( limit > 0 && iNow > limit ){ peaked = true; peakT = t; }
            else if( peaked && t - peakT > HOLD ) peaked = false;
            return peaked;
        }

        // An average over its rating, with 5 % hysteresis once over (0 = not checked)
 static bool over( double avg, double max, bool was ) { return max > 0 && avg > ( was ? 0.95 : 1 )*max; }

        double   iNow = 0, pNow = 0, iAvg = 0, pAvg = 0;
        uint64_t lastT = 0, peakT = 0;
        bool     peaked = false;

    private:
        void average( uint64_t t )
        {
            if( t <= lastT ) return;
            double k = gain( t );
            iAvg += ( iNow - iAvg )*k;
            pAvg += ( pNow - pAvg )*k;
            lastT = t;
        }
        double gain( uint64_t t ) const
        {
            double x = (double)( t - lastT )*( 1/TAU );
            return ( x < 0.01 ) ? x : 1-std::exp( -x );
        }
        double at( double now, double avg, uint64_t t ) const
        {
            if( t <= lastT ) return avg;
            return avg + ( now - avg )*gain( t );
        }
};

#endif
