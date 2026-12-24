/**
 * @file townerdat.cpp
 *
 * Implementation of towner data loading from TSV files.
 */
#include "tables/townerdat.hpp"

#include <charconv>
#include <expected>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <magic_enum/magic_enum.hpp>

#include "data/file.hpp"
#include "data/record_reader.hpp"

namespace devilution {

std::vector<TownerDataEntry> TownersDataEntries;
std::vector<TalkerStage> TalkerStages;
std::vector<TownThought> TownThoughts;
std::vector<TalkerTopic> TalkerTopics;
std::unordered_map<_talker_id, std::array<_speech_id, MAXQUESTS>> TownerQuestDialogTable;

namespace {

/**
 * @brief Generic enum parser using magic_enum.
 * @tparam EnumT The enum type to parse
 * @param value The string representation of the enum value
 * @return The parsed enum value, or an error message
 */
template <typename EnumT>
std::expected<EnumT, std::string> ParseEnum(std::string_view value)
{
	const auto enumValueOpt = magic_enum::enum_cast<EnumT>(value);
	if (enumValueOpt.has_value()) {
		return enumValueOpt.value();
	}
	return std::unexpected("Unknown enum value");
}

/**
 * @brief Parses a comma-separated list of values.
 * @tparam T The output type
 * @tparam Parser A callable that converts string_view to optional<T>
 * @param value The comma-separated string
 * @param out Vector to store parsed values (cleared first)
 * @param parser Function to parse individual tokens
 */
template <typename T, typename Parser>
void ParseCommaSeparatedList(std::string_view value, std::vector<T> &out, Parser parser)
{
	out.clear();
	if (value.empty()) return;

	size_t start = 0;
	while (start < value.size()) {
		size_t end = value.find(',', start);
		if (end == std::string_view::npos) end = value.size();

		std::string_view token = value.substr(start, end - start);
		if (auto result = parser(token)) {
			out.push_back(*result);
		}

		start = end + 1;
	}
}

/**
 * @brief Parses a comma-separated list of speech IDs.
 */
void ParseGossipTexts(std::string_view value, std::vector<_speech_id> &out)
{
	ParseCommaSeparatedList(value, out, [](std::string_view token) -> std::optional<_speech_id> {
		if (auto result = ParseSpeechId(token); result.has_value()) {
			return result.value();
		}
		return std::nullopt;
	});
}

/**
 * @brief Parses a comma-separated list of integers for animation frame order.
 */
void ParseAnimOrder(std::string_view value, std::vector<uint8_t> &out)
{
	ParseCommaSeparatedList(value, out, [](std::string_view token) -> std::optional<uint8_t> {
		int val = 0;
		if (auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), val); ec == std::errc()) {
			return static_cast<uint8_t>(val);
		}
		return std::nullopt;
	});
}

void LoadTownersFromFile()
{
	const std::string_view filename = "txtdata\\towners\\towners.tsv";
	DataFile dataFile = DataFile::loadOrDie(filename);
	dataFile.skipHeaderOrDie(filename);

	TownersDataEntries.clear();
	TownersDataEntries.reserve(dataFile.numRecords());

	for (DataFileRecord record : dataFile) {
		RecordReader reader { record, filename };
		TownerDataEntry &entry = TownersDataEntries.emplace_back();

		reader.read("type", entry.type, ParseEnum<_talker_id>);
		reader.readString("name", entry.name);
		reader.readString("shortName", entry.shortName);
		reader.readInt("position_x", entry.position.x);
		reader.readInt("position_y", entry.position.y);
		reader.read("direction", entry.direction, ParseEnum<Direction>);
		reader.readInt("animWidth", entry.animWidth);
		reader.readString("animPath", entry.animPath);
		reader.readOptionalInt("animFrames", entry.animFrames);
		reader.readOptionalInt("animDelay", entry.animDelay);

		std::string gossipStr;
		reader.readString("gossipTexts", gossipStr);
		ParseGossipTexts(gossipStr, entry.gossipTexts);

		std::string animOrderStr;
		reader.readString("animOrder", animOrderStr);
		ParseAnimOrder(animOrderStr, entry.animOrder);
	}

	TownersDataEntries.shrink_to_fit();
}

void ReadQuestCondition(RecordReader &reader, QuestCondition &condition)
{
	std::string value;
	reader.readString("quest", value);
	const size_t separator = value.find(':');
	if (separator == std::string::npos)
		return;
	const auto quest = magic_enum::enum_cast<quest_id>(std::string_view(value).substr(0, separator));
	std::string_view stateName = std::string_view(value).substr(separator + 1);
	if (const size_t second = stateName.find(':'); second != std::string_view::npos) {
		condition.progress = static_cast<uint8_t>(stateName[second + 1] - '0');
		stateName = stateName.substr(0, second);
	}
	const auto state = magic_enum::enum_cast<quest_state>(stateName);
	if (!quest.has_value() || !state.has_value())
		app_fatal(StrCat("Invalid quest condition: ", value));
	condition.quest = *quest;
	condition.state = *state;
}

void LoadTalkerStagesFromFile()
{
	TalkerStages.clear();
	const std::string_view filename = "txtdata\\towners\\talker_stages.tsv";
	std::expected<DataFile, DataFile::Error> dataFile = DataFile::load(filename);
	if (!dataFile.has_value())
		return; // Only provided by mods.
	dataFile->skipHeaderOrDie(filename);
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, filename };
		TalkerStage &entry = TalkerStages.emplace_back();
		reader.readString("shortName", entry.shortName);
		reader.readInt("minLevel", entry.minLevel);
		ReadQuestCondition(reader, entry.condition);
		std::string texts;
		reader.readString("texts", texts);
		entry.present = !texts.empty();
		ParseGossipTexts(texts, entry.texts);
	}
}

void LoadTalkerTopicsFromFile()
{
	TalkerTopics.clear();
	const std::string_view filename = "txtdata\\towners\\talker_topics.tsv";
	std::expected<DataFile, DataFile::Error> dataFile = DataFile::load(filename);
	if (!dataFile.has_value())
		return; // Only provided by mods.
	dataFile->skipHeaderOrDie(filename);
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, filename };
		TalkerTopic entry;
		reader.readString("shortName", entry.shortName);
		reader.readInt("minLevel", entry.minLevel);
		reader.readInt("maxLevel", entry.maxLevel);
		ReadQuestCondition(reader, entry.condition);
		reader.readString("question", entry.question);
		std::string text;
		std::vector<_speech_id> ids;
		reader.readString("answer", text);
		ParseGossipTexts(text, ids);
		entry.answer = ids.empty() ? TEXT_NONE : ids.front();
		ids.clear();
		reader.readString("requires", text);
		ParseGossipTexts(text, ids);
		entry.requires_ = ids.empty() ? TEXT_NONE : ids.front();
		if (entry.answer != TEXT_NONE)
			TalkerTopics.push_back(std::move(entry));
	}
}

void LoadTownThoughtsFromFile()
{
	TownThoughts.clear();
	const std::string_view filename = "txtdata\\towners\\town_thoughts.tsv";
	std::expected<DataFile, DataFile::Error> dataFile = DataFile::load(filename);
	if (!dataFile.has_value())
		return; // Only provided by mods.
	dataFile->skipHeaderOrDie(filename);
	for (DataFileRecord record : *dataFile) {
		RecordReader reader { record, filename };
		TownThought &entry = TownThoughts.emplace_back();
		reader.readInt("minLevel", entry.minLevel);
		std::string texts;
		reader.readString("texts", texts);
		ParseGossipTexts(texts, entry.texts);
	}
}

void LoadQuestDialogFromFile()
{
	const std::string_view filename = "txtdata\\towners\\quest_dialog.tsv";
	DataFile dataFile = DataFile::loadOrDie(filename);

	// Initialize table (will be populated as we read rows)
	TownerQuestDialogTable.clear();

	// Parse header to find which quest columns exist
	// Store the iterator to avoid temporary lifetime issues
	auto headerIt = dataFile.begin();
	DataFileRecord headerRecord = *headerIt;
	std::unordered_map<std::string, unsigned> columnMap;
	unsigned columnIndex = 0;
	for (DataFileField field : headerRecord) {
		columnMap[std::string(field.value())] = columnIndex++;
	}

	// Reset header position and skip for data reading
	dataFile.resetHeader();
	dataFile.skipHeaderOrDie(filename);

	// Find the towner_type column index
	if (!columnMap.contains("towner_type")) {
		return; // Invalid file format
	}
	unsigned townerTypeColIndex = columnMap["towner_type"];

	// Build quest column index map
	std::unordered_map<quest_id, unsigned> questColumnMap;
	for (quest_id quest : magic_enum::enum_values<quest_id>()) {
		if (quest == Q_INVALID || quest >= MAXQUESTS) continue;

		auto questName = std::string(magic_enum::enum_name(quest));
		if (columnMap.contains(questName)) {
			questColumnMap[quest] = columnMap[questName];
		}
	}

	// Read data rows
	for (DataFileRecord record : dataFile) {
		// Read all fields into a map keyed by column index for indexed access
		std::unordered_map<unsigned, std::string_view> fields;
		for (DataFileField field : record) {
			fields[field.column()] = field.value();
		}

		// Read towner_type
		if (!fields.contains(townerTypeColIndex)) {
			continue; // Invalid row
		}

		auto townerTypeResult = ParseEnum<_talker_id>(fields[townerTypeColIndex]);
		if (!townerTypeResult.has_value()) {
			continue; // Invalid towner type
		}
		_talker_id townerType = townerTypeResult.value();

		// Initialize row if it doesn't exist, then get reference
		auto [it, inserted] = TownerQuestDialogTable.try_emplace(townerType);
		if (inserted) {
			it->second.fill(TEXT_NONE);
		}
		auto &dialogRow = it->second;

		// Read quest columns that exist in this file
		for (const auto &[quest, colIndex] : questColumnMap) {
			if (!fields.contains(colIndex)) {
				continue; // Column missing in this row
			}

			auto speechResult = ParseSpeechId(fields[colIndex]);
			if (speechResult.has_value()) {
				dialogRow[quest] = speechResult.value();
			}
		}
	}
}

} // namespace

bool QuestCondition::isMet() const
{
	return !quest.has_value() || (Quests[*quest]._qactive == state && (!progress.has_value() || Quests[*quest]._qvar1 == *progress));
}

void LoadTownerData()
{
	LoadTownersFromFile();
	LoadQuestDialogFromFile();
	LoadTalkerStagesFromFile();
	LoadTalkerTopicsFromFile();
	LoadTownThoughtsFromFile();
}

_speech_id GetTownerQuestDialog(_talker_id type, quest_id quest)
{
	if (quest < 0 || quest >= MAXQUESTS) {
		return TEXT_NONE;
	}
	auto it = TownerQuestDialogTable.find(type);
	if (it == TownerQuestDialogTable.end()) {
		return TEXT_NONE;
	}
	return it->second[quest];
}

void SetTownerQuestDialog(_talker_id type, quest_id quest, _speech_id speech)
{
	if (quest < 0 || quest >= MAXQUESTS) {
		return;
	}
	// Initialize row if it doesn't exist
	auto [it, inserted] = TownerQuestDialogTable.try_emplace(type);
	if (inserted) {
		it->second.fill(TEXT_NONE);
	}
	it->second[quest] = speech;
}

} // namespace devilution
