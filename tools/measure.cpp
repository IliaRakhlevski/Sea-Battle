/**
 * @file measure.cpp
 * @brief Reproduces the "Measurements" table of the README.
 *
 * Two experiments, both silent games played through the library alone:
 *
 *   1. Shots needed to sink a whole fleet. Every one of 20,000 random fleets
 *      is attacked by three targeting strategies in turn, so the strategies
 *      are compared on exactly the same fleets:
 *        - random among the Unknown cells, never finishing a damaged ship off;
 *        - SimpleTargetingStrategy, the one the game uses;
 *        - the same, but searching on a checkerboard pattern while nothing
 *          is damaged.
 *
 *   2. Shots in a full game: 50,000 games of Session between two computer
 *      players, counted by an observer, both sides together.
 *
 * Every seed is fixed, so a run repeats exactly. The figures may still differ
 * in the last digit between compilers: the standard fixes what std::mt19937
 * produces, but not how std::uniform_int_distribution maps it onto a range.
 *
 * Build in Release - in Debug the asserts and the unoptimized code make the
 * run several times slower.
 */

#include "seabattle/enemy_map.hpp"
#include "seabattle/own_board.hpp"
#include "seabattle/placement_strategy.hpp"
#include "seabattle/session.hpp"
#include "seabattle/targeting_strategy.hpp"

#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <random>
#include <vector>

using namespace seabattle;

namespace {

    using seed_type = std::mt19937::result_type;

    /** @brief Every cell of the map currently in the given state. */
    std::vector<Coords> cells_in_state(const EnemyMap& map, EnemyCellState state)
    {
        std::vector<Coords> found;

        for (std::size_t row = 0; row < board_size; ++row)
            for (std::size_t col = 0; col < board_size; ++col)
                if (map.cells()(row, col) == state)
                    found.push_back(Coords{ row, col });

        return found;
    }

    /** @brief One of the candidates, chosen uniformly. @pre not empty. */
    Coords pick(std::mt19937& gen, const std::vector<Coords>& candidates)
    {
        std::uniform_int_distribution<std::size_t> which(0, candidates.size() - 1);
        return candidates[which(gen)];
    }

    /** @brief The baseline: fire at random, never finish a damaged ship off. */
    class RandomTargeting : public ITargetingStrategy
    {
        std::mt19937 gen_;

    public:
        explicit RandomTargeting(seed_type seed) : gen_(seed) {}

        [[nodiscard]] Coords next_target(const EnemyMap& map) override
        {
            return pick(gen_, cells_in_state(map, EnemyCellState::Unknown));
        }
    };

    /**
     * @brief SimpleTargetingStrategy with a checkerboard search.
     *
     * While nothing is damaged it fires only at cells of one colour of the
     * checkerboard, and at any Unknown cell once that colour is used up.
     * Finishing a damaged ship off is left to SimpleTargetingStrategy itself.
     */
    class CheckerboardTargeting : public ITargetingStrategy
    {
        std::mt19937 gen_;
        SimpleTargetingStrategy finisher_;
        std::size_t colour_;   ///< 0 or 1: which colour of the board is searched.

    public:
        explicit CheckerboardTargeting(seed_type seed)
            : gen_(seed), finisher_(seed + 1), colour_(seed % 2) {}

        [[nodiscard]] Coords next_target(const EnemyMap& map) override
        {
            if (!cells_in_state(map, EnemyCellState::Hit).empty())
                return finisher_.next_target(map);

            const std::vector<Coords> unknown = cells_in_state(map, EnemyCellState::Unknown);
            std::vector<Coords> same_colour;

            for (const Coords& cell : unknown)
                if ((cell.row + cell.col) % 2 == colour_)
                    same_colour.push_back(cell);

            return pick(gen_, same_colour.empty() ? unknown : same_colour);
        }
    };

    /**
     * @brief Shots one strategy needs to sink a whole fleet.
     * @return the number of shots, or -1 if the fleet or a shot was refused.
     */
    int shots_to_sink(const std::vector<Placement>& ships, ITargetingStrategy& targeting)
    {
        OwnBoard board;
        if (!board.deploy(ships))
            return -1;

        EnemyMap map;
        int shots = 0;

        while (map.sunk_ships() < ship_count)
        {
            const Coords at = targeting.next_target(map);
            const std::optional<ShotResult> result = board.receive_shot(at);
            if (!result)
                return -1;

            map.record(at, *result);
            ++shots;
        }

        return shots;
    }

    /** @brief Counts the shots of both sides. */
    class ShotCounter : public IGameObserver
    {
    public:
        long long shots = 0;

        void on_shot(Side, const Coords&, ShotResult) override { ++shots; }
        void on_game_over(Side) override {}
    };

    /** @brief Builds a computer player: automatic placement, simple targeting. */
    PlayerSetup computer(seed_type placement_seed, seed_type targeting_seed)
    {
        return PlayerSetup{ std::make_unique<AutomaticPlacementStrategy>(placement_seed),
                            std::make_unique<SimpleTargetingStrategy>(targeting_seed) };
    }

} // namespace

int main()
{
    std::cout << std::fixed << std::setprecision(1);

    // --- 1. shots to sink a whole fleet, three strategies, the same fleets ---
    {
        const seed_type fleets = 20000;
        long long random_total = 0;
        long long simple_total = 0;
        long long checkerboard_total = 0;

        for (seed_type i = 0; i < fleets; ++i)
        {
            AutomaticPlacementStrategy placement(1000003 + i);
            const PlacementResult ships = placement.make_placement();
            if (!ships)
            {
                std::cerr << "placement failed for fleet " << i << '\n';
                return EXIT_FAILURE;
            }

            RandomTargeting random_shooter(7 * i + 1);
            SimpleTargetingStrategy simple(7 * i + 2);
            CheckerboardTargeting checkerboard(7 * i + 3);

            const int random_shots = shots_to_sink(*ships, random_shooter);
            const int simple_shots = shots_to_sink(*ships, simple);
            const int checkerboard_shots = shots_to_sink(*ships, checkerboard);

            if (random_shots < 0 || simple_shots < 0 || checkerboard_shots < 0)
            {
                std::cerr << "a shot was refused on fleet " << i << '\n';
                return EXIT_FAILURE;
            }

            random_total += random_shots;
            simple_total += simple_shots;
            checkerboard_total += checkerboard_shots;
        }

        const double count = static_cast<double>(fleets);
        const auto average = [count](long long total) {
            return static_cast<double>(total) / count;
        };

        std::cout << "Shots to sink the whole fleet, " << fleets << " random fleets:\n"
                  << "  random, no finishing off       " << average(random_total) << '\n'
                  << "  SimpleTargetingStrategy        " << average(simple_total) << '\n'
                  << "  the same, checkerboard search  " << average(checkerboard_total) << '\n'
                  << "  saved by the checkerboard      "
                  << average(simple_total - checkerboard_total) << "\n\n";
    }

    // --- 2. a full game between two computer players --------------------------
    {
        const seed_type games = 50000;
        long long total = 0;

        for (seed_type i = 0; i < games; ++i)
        {
            Session session(computer(4 * i + 1, 4 * i + 2), computer(4 * i + 3, 4 * i + 4), i);
            ShotCounter counter;
            session.add_observer(counter);

            if (!session.run())
            {
                std::cerr << "game " << i << " did not finish\n";
                return EXIT_FAILURE;
            }

            total += counter.shots;
        }

        std::cout << "Shots in a full game, both sides, " << games << " games: "
                  << static_cast<double>(total) / static_cast<double>(games) << '\n';
    }

    return EXIT_SUCCESS;
}
