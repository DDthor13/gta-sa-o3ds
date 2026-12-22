#ifndef GTASA_3DS_POPULATION_TALLY_H
#define GTASA_3DS_POPULATION_TALLY_H

// Frame points at which test builds time loading and the making of pedestrians and cars.
enum PortPopulationMark {
    // Radar tiles load, then CStreaming::Update runs with its model conversions
    PORT_POPULATION_LOAD,
    PORT_POPULATION_STREAM,
    PORT_POPULATION_CONVERT,
    PORT_POPULATION_CONVERTED,
    PORT_POPULATION_LOADED,
    // An unpaused frame comes to the population update
    PORT_POPULATION_FRAME,
    // Around CPopulation::Update when it may add pedestrians
    PORT_POPULATION_PEDS,
    PORT_POPULATION_PEDS_DONE,
    // Around CCarCtrl::GenerateRandomCars
    PORT_POPULATION_CARS,
    PORT_POPULATION_CARS_DONE,
};

#ifdef GTASA_3DS_TEST_HARNESS
void PortTestPopulationMark(int mark);
#define PORT_POPULATION_MARK(mark) PortTestPopulationMark(mark)
#else
#define PORT_POPULATION_MARK(mark)
#endif

// One of the PORT_UPDATE_COUNT values summed since the last snap, this frame included.
#if defined(GTASA_3DS_COUNTERS) && defined(GTASA_3DS_UPDATE_STAGES)
unsigned PortUpdateCounted(int count);
#else
static inline unsigned PortUpdateCounted(int)
{
    return 0;
}
#endif

#endif
