// Host unit tests for 3DS fire point light budget and burnable-object filter helpers
#include "fire_budget_3ds.h"

#include <stdio.h>

static int failures = 0;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void CheckLightBudgetDedupAndCap()
{
    PortFireLightBudget budget;
    budget.count = 99;
    PortFireLightBudgetReset(NULL);
    PortFireLightBudgetReset(&budget);
    CHECK(budget.count == 0);

    CHECK(!PortFireLightBudgetTake(NULL, 0.0f, 0.0f, 0.0f));
    CHECK(PORT_3DS_MAX_FIRE_POINT_LIGHTS == 6);
    CHECK(PORT_3DS_FIRE_LIGHT_DEDUP_DIST_SQR == 16.0f);
    CHECK(PORT_3DS_FIRE_LIGHT_MAX_DIST_SQR == 625.0f);

    // First fire claims slot 0 at the origin.
    CHECK(PortFireLightBudgetTake(&budget, 0.0f, 0.0f, 0.0f));
    CHECK(budget.count == 1);

    // Clustered fires within 4.0 m along axes or 3D diagonal are deduplicated.
    CHECK(!PortFireLightBudgetTake(&budget, 0.0f, 0.0f, 0.0f));
    CHECK(!PortFireLightBudgetTake(&budget, 3.9f, 0.0f, 0.0f));
    CHECK(!PortFireLightBudgetTake(&budget, 0.0f, -3.5f, 0.0f));
    CHECK(!PortFireLightBudgetTake(&budget, 2.0f, 2.0f, 2.0f));
    CHECK(budget.count == 1);

    // Fires at or beyond 4.0 m claim remaining slots up to the 6-light cap.
    CHECK(PortFireLightBudgetTake(&budget, 4.0f, 0.0f, 0.0f));
    CHECK(PortFireLightBudgetTake(&budget, 8.0f, 0.0f, 0.0f));
    CHECK(PortFireLightBudgetTake(&budget, 12.0f, 0.0f, 0.0f));
    CHECK(PortFireLightBudgetTake(&budget, 16.0f, 0.0f, 0.0f));
    CHECK(PortFireLightBudgetTake(&budget, 20.0f, 0.0f, 0.0f));
    CHECK(budget.count == 6);

    // Near-duplicate of a later slot is still rejected, as is a 7th distinct fire.
    CHECK(!PortFireLightBudgetTake(&budget, 12.0f, 1.0f, 0.0f));
    CHECK(!PortFireLightBudgetTake(&budget, 30.0f, 0.0f, 0.0f));
    CHECK(budget.count == 6);

    // Resetting clears recorded coordinates so the same positions can be taken again.
    PortFireLightBudgetReset(&budget);
    CHECK(budget.count == 0);
    CHECK(PortFireLightBudgetTake(&budget, 0.0f, 0.0f, 0.0f));
    CHECK(PortFireLightBudgetTake(&budget, 0.0f, 0.0f, 4.0f));
    CHECK(budget.count == 2);
}

static void CheckBurnableObjectFilter()
{
    const int grassPlantModel = 804;
    const int grassHouseModel = 805;

    CHECK(PortFireObjectCanBurn(grassPlantModel, grassPlantModel, grassHouseModel));
    CHECK(PortFireObjectCanBurn(grassHouseModel, grassPlantModel, grassHouseModel));
    CHECK(!PortFireObjectCanBurn(0, grassPlantModel, grassHouseModel));
    CHECK(!PortFireObjectCanBurn(803, grassPlantModel, grassHouseModel));
    CHECK(!PortFireObjectCanBurn(806, grassPlantModel, grassHouseModel));
    CHECK(!PortFireObjectCanBurn(-1, grassPlantModel, grassHouseModel));
}

int main()
{
    CheckLightBudgetDedupAndCap();
    CheckBurnableObjectFilter();
    return failures != 0 ? 1 : 0;
}
