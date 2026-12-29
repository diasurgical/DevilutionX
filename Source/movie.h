/**
 * @file movie.h
 *
 * Interface of video playback.
 */
#pragma once

#include <cstdint>
#include <initializer_list>

namespace devilution {

extern bool movie_playing;
extern bool loop_movie;

/**
 * @brief Start playback of a given video.
 * @param pszMovie The file name of the video
 * @param user_can_close Set to false to make the video unskippable.
 * @param maxDurationMs Optional playback limit in milliseconds; zero means no limit.
 */
void play_movie(const char *pszMovie, bool user_can_close, uint32_t maxDurationMs = 0);

/**
 * @brief Fade to black and play a video
 * @param pszMovie file path of movie
 */
void PlayInGameMovie(const char *pszMovie);
/** @brief Play consecutive movies and optionally a timed, skippable looping end card, then return to gameplay. */
void PlayInGameMovies(std::initializer_list<const char *> movies, const char *endCard = nullptr, uint32_t endCardDurationMs = 0);

} // namespace devilution
