#include "ScriptTranslation.h"

#include "OldSchoolPickups.h"
#include "ScriptApi.h"

#include <algorithm>
#include <array>
#include <deque>
#include <format>
#include <map>
#include <set>
#include <tuple>

namespace porting::iw3_iw4
{
    namespace
    {
        constexpr std::string_view CREATEFX_HEADER = "//_createfx generated. Do not touch!!";
        constexpr std::string_view CREATEFX_INCLUDES = "\n#include common_scripts\\utility;\n#include common_scripts\\_createfx;";

        constexpr std::array IW3_DEVELOPER_FUNCTIONS{
            std::string_view("assert"),
            std::string_view("assertex"),
            std::string_view("assertmsg"),
            std::string_view("closefile"),
            std::string_view("createprintchannel"),
            std::string_view("fgetarg"),
            std::string_view("fprintfields"),
            std::string_view("fprintln"),
            std::string_view("freadln"),
            std::string_view("getentbynum"),
            std::string_view("line"),
            std::string_view("openfile"),
            std::string_view("print"),
            std::string_view("print3d"),
            std::string_view("println"),
            std::string_view("setprintchannel"),
        };

        constexpr std::array IW3_DEVELOPER_METHODS{
            std::string_view("devaddpitch"),
            std::string_view("devaddroll"),
            std::string_view("devaddyaw"),
        };

        struct LoadedScript
        {
            std::string m_path;
            std::string m_text;
            bool m_map_zone = false;
            std::optional<ScriptAnalysis> m_analysis;
            std::string m_error;
        };

        bool IsIw3DeveloperBuiltin(const std::string& name, const bool method)
        {
            if (method)
                return std::ranges::find(IW3_DEVELOPER_METHODS, name) != IW3_DEVELOPER_METHODS.end();
            return std::ranges::find(IW3_DEVELOPER_FUNCTIONS, name) != IW3_DEVELOPER_FUNCTIONS.end();
        }

        std::vector<std::pair<std::size_t, std::size_t>> DeveloperSpans(const ScriptAnalysis& analysis)
        {
            std::vector<std::pair<std::size_t, std::size_t>> spans;
            for (const auto& call : analysis.m_calls)
            {
                if (!call.m_pointer && IsIw3DeveloperBuiltin(call.m_name, call.m_method))
                    spans.emplace_back(call.m_name_token, call.m_close_token);
            }
            return spans;
        }

        bool InSpans(const std::vector<std::pair<std::size_t, std::size_t>>& spans, const std::size_t token)
        {
            return std::ranges::any_of(spans,
                                       [token](const auto& span)
                                       {
                                           return token > span.first && token <= span.second;
                                       });
        }

        std::string BaseName(const std::string& path)
        {
            const auto slash = path.rfind('/');
            auto name = slash == std::string::npos ? path : path.substr(slash + 1u);
            if (name.ends_with(".gsc"))
                name.resize(name.size() - 4u);
            return name;
        }

        class ScriptCache
        {
        public:
            explicit ScriptCache(const ScriptSourceLookup& lookup)
                : m_lookup(lookup)
            {
            }

            const LoadedScript* Get(const std::string& path)
            {
                if (const auto found = m_scripts.find(path); found != m_scripts.end())
                    return found->second.has_value() ? &*found->second : nullptr;
                auto source = m_lookup(path);
                if (!source)
                {
                    m_scripts.emplace(path, std::nullopt);
                    return nullptr;
                }
                LoadedScript script;
                script.m_path = path;
                script.m_text = std::move(source->m_text);
                script.m_map_zone = source->m_map_zone;
                auto analysis = AnalyzeScript(script.m_text);
                if (analysis)
                    script.m_analysis = std::move(*analysis);
                else
                    script.m_error = analysis.error();
                return &*m_scripts.emplace(path, std::move(script)).first->second;
            }

        private:
            const ScriptSourceLookup& m_lookup;
            std::map<std::string, std::optional<LoadedScript>> m_scripts;
        };

        bool Defines(const LoadedScript* script, const std::string& function)
        {
            return script && script->m_analysis && std::ranges::find(script->m_analysis->m_functions, function) != script->m_analysis->m_functions.end();
        }

        std::optional<std::string> ResolveUnqualified(ScriptCache& cache, const LoadedScript& script, const std::string& function)
        {
            if (Defines(&script, function))
                return script.m_path;
            for (const auto& file : script.m_analysis->m_files)
            {
                if (!file.m_include)
                    continue;
                const auto path = ScriptPathOf(file.m_path);
                if (Defines(cache.Get(path), function))
                    return path;
            }
            return std::nullopt;
        }

        using Node = std::pair<std::string, std::string>;

        std::optional<std::string> ResolveIncluded(ScriptCache& cache, const ScriptAnalysis& analysis, const std::string& function)
        {
            for (const auto& file : analysis.m_files)
            {
                if (!file.m_include)
                    continue;
                const auto path = ScriptPathOf(file.m_path);
                if (Defines(cache.Get(path), function))
                    return path;
            }
            return std::nullopt;
        }

        std::optional<std::pair<std::size_t, std::size_t>> FunctionTokens(const ScriptAnalysis& analysis, const std::string& function)
        {
            const auto found = std::ranges::find(analysis.m_functions, function);
            if (found == analysis.m_functions.end())
                return std::nullopt;
            return analysis.m_function_tokens[static_cast<std::size_t>(found - analysis.m_functions.begin())];
        }

        bool SameToken(const ScriptToken& a, const ScriptToken& b)
        {
            if (a.m_kind != b.m_kind)
                return false;
            if (a.m_kind != ScriptTokenKind::IDENTIFIER)
                return a.m_text == b.m_text;
            return std::ranges::equal(a.m_text,
                                      b.m_text,
                                      [](const char x, const char y)
                                      {
                                          const auto lower = [](const char c)
                                          {
                                              return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
                                          };
                                          return lower(x) == lower(y);
                                      });
        }

        std::string Lower(const std::string_view text)
        {
            std::string lowered;
            for (const auto c : text)
                lowered.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
            return lowered;
        }

        bool DefinesCharacterSet(ScriptCache& destination, const std::string& set)
        {
            const auto* teams = destination.Get("maps/mp/gametypes/_teams.gsc");
            if (!teams || !teams->m_analysis)
                return false;
            const auto& t = teams->m_analysis->m_tokens;
            for (std::size_t i = 0u; i + 1u < t.size(); i++)
            {
                if (t[i].m_kind == ScriptTokenKind::IDENTIFIER && Lower(t[i].m_text) == "case" && t[i + 1u].m_kind == ScriptTokenKind::STRING
                    && t[i + 1u].m_text == set)
                    return true;
            }
            return false;
        }

        std::optional<std::size_t> DeveloperBlockAt(const ScriptAnalysis& analysis, const std::size_t token)
        {
            const auto& t = analysis.m_tokens;
            if (t[token].m_kind != ScriptTokenKind::PUNCTUATION || t[token].m_text != "/#")
                return std::nullopt;
            for (auto end = token + 1u; end < t.size(); end++)
            {
                if (t[end].m_kind == ScriptTokenKind::PUNCTUATION && t[end].m_text == "#/")
                    return end;
            }
            return std::nullopt;
        }

        class SharedCorrespondence
        {
        public:
            SharedCorrespondence(ScriptCache& source, ScriptCache& destination)
                : m_source(source),
                  m_destination(destination)
            {
            }

            std::optional<std::string> Check(const std::string& path, const std::string& function)
            {
                return Check(path, function, path, function);
            }

            std::optional<std::string>
                Check(const std::string& path, const std::string& function, const std::string& destinationPath, const std::string& destinationFunction)
            {
                const Key key{path, function, destinationPath, destinationFunction};
                if (const auto found = m_checked.find(key); found != m_checked.end())
                    return found->second;
                if (!m_checking.insert(key).second)
                    return std::nullopt;
                auto result = Compute(path, function, destinationPath, destinationFunction);
                m_checking.erase(key);
                m_checked.emplace(key, result);
                return result;
            }

        private:
            using Key = std::tuple<std::string, std::string, std::string, std::string>;

            static void Note(std::optional<std::string>& reason, std::string found)
            {
                if (!reason)
                    reason = std::move(found);
            }

            static std::string Name(const std::string& path, const std::string& function)
            {
                return std::format("{}::{}", path, function);
            }

            std::optional<std::string>
                Compute(const std::string& path, const std::string& function, const std::string& destinationPath, const std::string& destinationFunction)
            {
                const auto* source = m_source.Get(path);
                const auto* destination = m_destination.Get(destinationPath);
                if (!source || !source->m_analysis)
                    return std::format("IW3's \"{}\" can't be read", path);
                if (!destination)
                    return std::format("IW4 has no script \"{}\"", destinationPath);
                if (!destination->m_analysis)
                    return std::format("IW4's \"{}\" can't be read: {}", destinationPath, destination->m_error);
                const auto& a = *source->m_analysis;
                const auto& b = *destination->m_analysis;
                const auto range = FunctionTokens(a, function);
                const auto other = FunctionTokens(b, destinationFunction);
                if (!range)
                    return std::format("IW3's \"{}\" doesn't define {}", path, function);
                if (!other)
                    return std::format("IW4's \"{}\" doesn't define {}", destinationPath, destinationFunction);

                std::map<std::size_t, const ScriptFileReference*> sourceFiles, destinationFiles;
                for (const auto& file : a.m_files)
                {
                    if (!file.m_include)
                        sourceFiles.emplace(file.m_first_token, &file);
                }
                for (const auto& file : b.m_files)
                {
                    if (!file.m_include)
                        destinationFiles.emplace(file.m_first_token, &file);
                }

                const auto differs = [&](const std::size_t i, const std::size_t j)
                {
                    return std::format("{} differs from IW4's {} (IW3 line {}, IW4 line {})",
                                       Name(path, function),
                                       Name(destinationPath, destinationFunction),
                                       a.m_tokens[std::min(i, range->second)].m_line,
                                       b.m_tokens[std::min(j, other->second)].m_line);
                };

                struct Pair
                {
                    std::size_t m_token;
                    std::string m_source_path;
                    std::string m_source_function;
                    std::optional<std::string> m_destination_path;
                    std::string m_destination_function;
                };

                const auto unqualifiedCall = [](const ScriptAnalysis& analysis, const std::size_t at, const std::string& function)
                {
                    const auto& t = analysis.m_tokens;
                    return t[at].m_kind == ScriptTokenKind::IDENTIFIER && Lower(t[at].m_text) == function && at + 1u < t.size()
                           && t[at + 1u].m_kind == ScriptTokenKind::PUNCTUATION && t[at + 1u].m_text == "(" && (at == 0u || t[at - 1u].m_text != "::");
                };
                std::vector<Pair> pairs;
                auto i = range->first + 1u;
                auto j = other->first + 1u;
                for (; i <= range->second && j <= other->second;)
                {
                    const auto sourceFile = sourceFiles.find(i);
                    const auto destinationFile = destinationFiles.find(j);
                    if (sourceFile != sourceFiles.end() && destinationFile != destinationFiles.end())
                    {
                        pairs.emplace_back(i,
                                           ScriptPathOf(sourceFile->second->m_path),
                                           sourceFile->second->m_function,
                                           ScriptPathOf(destinationFile->second->m_path),
                                           destinationFile->second->m_function);
                        i = sourceFile->second->m_last_token + 1u;
                        j = destinationFile->second->m_last_token + 1u;
                        continue;
                    }
                    if (sourceFile != sourceFiles.end() && unqualifiedCall(b, j, sourceFile->second->m_function))
                    {
                        const auto& name = sourceFile->second->m_function;
                        pairs.emplace_back(i, ScriptPathOf(sourceFile->second->m_path), name, ResolveUnqualified(m_destination, *destination, name), name);
                        i = sourceFile->second->m_last_token + 3u;
                        j++;
                        continue;
                    }
                    if (destinationFile != destinationFiles.end() && unqualifiedCall(a, i, destinationFile->second->m_function))
                    {
                        const auto& name = destinationFile->second->m_function;
                        const auto resolved = ResolveUnqualified(m_source, *source, name);
                        if (!resolved)
                            return differs(i, j);
                        pairs.emplace_back(i, *resolved, name, ScriptPathOf(destinationFile->second->m_path), name);
                        i++;
                        j = destinationFile->second->m_last_token + 3u;
                        continue;
                    }
                    if (const auto block = DeveloperBlockAt(a, i))
                    {
                        i = *block + 1u;
                        continue;
                    }
                    if (const auto block = DeveloperBlockAt(b, j))
                    {
                        j = *block + 1u;
                        continue;
                    }
                    if (!SameToken(a.m_tokens[i], b.m_tokens[j]))
                        return differs(i, j);
                    i++;
                    j++;
                }
                if (i <= range->second || j <= other->second)
                    return differs(i, j);

                const auto spans = DeveloperSpans(a);
                std::optional<std::string> builtinReason;
                for (const auto& call : a.m_calls)
                {
                    if (call.m_caller != function || call.m_developer || InSpans(spans, call.m_name_token))
                        continue;
                    if (std::ranges::any_of(pairs,
                                            [&call](const Pair& pair)
                                            {
                                                return pair.m_token == call.m_name_token;
                                            }))
                        continue;
                    const auto inSource = ResolveUnqualified(m_source, *source, call.m_name);
                    const auto inDestination = ResolveUnqualified(m_destination, *destination, call.m_name);
                    if (inSource || inDestination)
                    {
                        if (!inSource || !inDestination)
                        {
                            Note(builtinReason,
                                 std::format("{} calls {}, which resolves to a script function in one game and a builtin in the other",
                                             Name(path, function),
                                             call.m_name));
                            continue;
                        }
                        if (auto reason = Check(*inSource, call.m_name, *inDestination, call.m_name))
                            Note(builtinReason, std::move(*reason));
                        continue;
                    }
                    if (call.m_pointer)
                    {
                        Note(builtinReason, std::format("{} points to {}, which nothing defines", Name(path, function), call.m_name));
                        continue;
                    }
                    const auto rule = Iw3BuiltinRule(call.m_name, call.m_method);
                    if (rule.m_correspondence != BuiltinCorrespondence::SAME)
                    {
                        m_unestablished.insert(std::format("{}{}", call.m_method ? "method " : "", call.m_name));
                        Note(builtinReason,
                             std::format("{} calls the {} {}, whose IW4 correspondence is not established",
                                         Name(path, function),
                                         call.m_method ? "method" : "function",
                                         call.m_name));
                    }
                }
                const auto developerToken = [&a, &spans](const std::size_t token)
                {
                    return InSpans(spans, token)
                           || std::ranges::any_of(a.m_calls,
                                                  [token](const ScriptCall& call)
                                                  {
                                                      return call.m_developer && call.m_name_token <= token && token <= call.m_close_token;
                                                  });
                };
                for (const auto& pair : pairs)
                {
                    if (developerToken(pair.m_token))
                        continue;
                    if (pair.m_source_function != pair.m_destination_function || !pair.m_destination_path)
                    {
                        Note(builtinReason,
                             std::format("{} calls {}, which IW4's {} doesn't resolve the same way",
                                         Name(path, function),
                                         pair.m_source_function,
                                         Name(destinationPath, destinationFunction)));
                        continue;
                    }
                    if (auto reason = Check(pair.m_source_path, pair.m_source_function, *pair.m_destination_path, pair.m_destination_function))
                        Note(builtinReason, std::move(*reason));
                }
                if (builtinReason)
                    return builtinReason;
                for (const auto& reference : a.m_references)
                {
                    if (reference.m_caller != function || reference.m_developer || InSpans(spans, reference.m_first_token))
                        continue;
                    if (!reference.m_name)
                        return std::format("{} passes a computed {} name", Name(path, function), ScriptAssetKindName(reference.m_kind));
                    return std::format("{} names the {} \"{}\", which IW4's copy would resolve to IW4's asset",
                                       Name(path, function),
                                       ScriptAssetKindName(reference.m_kind),
                                       *reference.m_name);
                }
                return std::nullopt;
            }

        public:
            std::set<std::string> m_unestablished;

        private:
            ScriptCache& m_source;
            ScriptCache& m_destination;
            std::map<Key, std::optional<std::string>> m_checked;
            std::set<Key> m_checking;
        };

        struct Graph
        {
            std::map<Node, std::vector<Node>> m_edges;
            std::set<Node> m_reachable;

            void Reach(const Node& root)
            {
                std::deque<Node> pending{root};
                while (!pending.empty())
                {
                    const auto node = pending.front();
                    pending.pop_front();
                    if (!m_reachable.insert(node).second)
                        continue;
                    if (const auto found = m_edges.find(node); found != m_edges.end())
                    {
                        for (const auto& next : found->second)
                            pending.emplace_back(next);
                    }
                }
            }

            [[nodiscard]] bool FileReached(const std::string& path) const
            {
                return std::ranges::any_of(m_reachable,
                                           [&path](const Node& node)
                                           {
                                               return node.first == path;
                                           });
            }
        };

        void MarkMultiplayer(std::vector<ScriptIssue>& issues, const Graph& graph)
        {
            for (auto& issue : issues)
            {
                if (issue.m_developer)
                {
                    issue.m_multiplayer = false;
                    continue;
                }
                issue.m_multiplayer = issue.m_caller.empty() ? graph.FileReached(issue.m_path) : graph.m_reachable.contains(Node{issue.m_path, issue.m_caller});
            }
        }

        void Locate(std::vector<ScriptIssue>& issues, const std::size_t token, const bool compiles)
        {
            issues.back().m_token = token;
            issues.back().m_compiles = compiles;
        }

        std::optional<std::pair<std::size_t, std::size_t>> DeveloperBlock(const ScriptAnalysis& analysis, const std::size_t token)
        {
            const auto& t = analysis.m_tokens;
            std::optional<std::size_t> open;
            for (std::size_t i = 0u; i < t.size(); i++)
            {
                if (t[i].m_kind != ScriptTokenKind::PUNCTUATION)
                    continue;
                if (t[i].m_text == "/#")
                    open = i;
                else if (t[i].m_text == "#/" && open)
                {
                    if (*open < token && token < i)
                        return std::make_pair(*open, i);
                    open.reset();
                }
            }
            return std::nullopt;
        }

        ScriptIssue MakeIssue(const ScriptIssueKind kind,
                              const std::string& path,
                              const std::string& caller,
                              const unsigned line,
                              std::string name,
                              const bool developer,
                              std::string detail)
        {
            return ScriptIssue{kind, path, caller, line, std::move(name), developer, false, std::move(detail)};
        }

        void ReferenceIssues(const std::string& path,
                             const ScriptAnalysis& analysis,
                             const std::vector<std::pair<std::size_t, std::size_t>>& spans,
                             const std::string& sourceMap,
                             std::vector<ScriptIssue>& issues,
                             unsigned* references,
                             unsigned* rewritable)
        {
            for (const auto& reference : analysis.m_references)
            {
                if (reference.m_resolved_elsewhere)
                    continue;
                if (references)
                    (*references)++;
                const auto developer = reference.m_developer || InSpans(spans, reference.m_first_token);
                if (!reference.m_name)
                {
                    issues.emplace_back(MakeIssue(ScriptIssueKind::COMPUTED_REFERENCE,
                                                  path,
                                                  reference.m_caller,
                                                  reference.m_line,
                                                  reference.m_function,
                                                  developer,
                                                  std::format("passes a computed {} name", ScriptAssetKindName(reference.m_kind))));
                    Locate(issues, reference.m_first_token, true);
                    continue;
                }
                auto convertible = true;
                switch (reference.m_kind)
                {
                case ScriptAssetKind::MENU:
                case ScriptAssetKind::SHELLSHOCK:
                case ScriptAssetKind::RUMBLE:
                case ScriptAssetKind::STRINGTABLE:
                    convertible = false;
                    break;
                case ScriptAssetKind::VISION:
                    convertible = reference.m_function == "visionsetnaked" || (!sourceMap.empty() && *reference.m_name == sourceMap);
                    break;
                default:
                    break;
                }
                if (convertible)
                {
                    if (rewritable)
                        (*rewritable)++;
                    continue;
                }
                issues.emplace_back(
                    MakeIssue(ScriptIssueKind::UNCONVERTED_REFERENCE,
                              path,
                              reference.m_caller,
                              reference.m_line,
                              *reference.m_name,
                              developer,
                              std::format("names the {} \"{}\", which has no converter", ScriptAssetKindName(reference.m_kind), *reference.m_name)));
                Locate(issues, reference.m_first_token, true);
            }
        }

        bool IsLevelField(const std::vector<ScriptToken>& t, const std::size_t at)
        {
            return at + 2u < t.size() && t[at].m_kind == ScriptTokenKind::IDENTIFIER && Lower(t[at].m_text) == "level"
                   && t[at + 1u].m_kind == ScriptTokenKind::PUNCTUATION && t[at + 1u].m_text == "." && t[at + 2u].m_kind == ScriptTokenKind::IDENTIFIER
                   && (at == 0u || t[at - 1u].m_text != ".");
        }

        void ResolveLevelValues(std::vector<ScriptUnit>& units)
        {
            struct Write
            {
                std::size_t m_unit;
                std::optional<std::size_t> m_value;
            };

            std::map<std::string, std::vector<Write>> writes;
            for (std::size_t u = 0u; u < units.size(); u++)
            {
                const auto& t = units[u].m_analysis.m_tokens;
                for (std::size_t i = 0u; i < t.size(); i++)
                {
                    if (!IsLevelField(t, i))
                        continue;
                    const auto next = i + 3u;
                    if (next >= t.size() || t[next].m_kind != ScriptTokenKind::PUNCTUATION)
                        continue;
                    const auto& op = t[next].m_text;
                    if (op == "=" || op == "+=" || op == "-=" || op == "[" || op == "++" || op == "--" || op == "|=" || op == "&=")
                    {
                        const auto literal = op == "=" && next + 2u < t.size() && t[next + 1u].m_kind == ScriptTokenKind::STRING
                                             && t[next + 2u].m_kind == ScriptTokenKind::PUNCTUATION && t[next + 2u].m_text == ";";
                        writes[Lower(t[i + 2u].m_text)].emplace_back(u, literal ? std::optional(next + 1u) : std::nullopt);
                    }
                }
            }

            std::vector<std::pair<std::size_t, ScriptAssetReference>> added;
            for (auto& unit : units)
            {
                const auto& t = unit.m_analysis.m_tokens;
                for (auto& reference : unit.m_analysis.m_references)
                {
                    if (reference.m_name || reference.m_last_token != reference.m_first_token + 2u || !IsLevelField(t, reference.m_first_token))
                        continue;
                    const auto found = writes.find(Lower(t[reference.m_first_token + 2u].m_text));
                    if (found == writes.end() || found->second.size() != 1u || !found->second.front().m_value)
                        continue;
                    const auto& write = found->second.front();
                    const auto& value = units[write.m_unit].m_analysis.m_tokens[*write.m_value];
                    reference.m_name = value.m_text;
                    ScriptAssetReference assignment = reference;
                    assignment.m_first_token = *write.m_value;
                    assignment.m_last_token = *write.m_value;
                    assignment.m_line = value.m_line;
                    added.emplace_back(write.m_unit, std::move(assignment));
                    reference.m_resolved_elsewhere = true;
                }
            }
            for (auto& [index, reference] : added)
                units[index].m_analysis.m_references.emplace_back(std::move(reference));
        }

        struct CreateFxEntry
        {
            std::string m_key;
            std::size_t m_value_token;
        };

        std::vector<CreateFxEntry> CreateFxValues(const ScriptAnalysis& analysis)
        {
            std::vector<CreateFxEntry> entries;
            const auto& t = analysis.m_tokens;
            for (std::size_t i = 0u; i + 7u < t.size(); i++)
            {
                const auto is = [&t](const std::size_t at, const std::string_view text)
                {
                    return t[at].m_kind == ScriptTokenKind::PUNCTUATION && t[at].m_text == text;
                };
                if (t[i].m_kind == ScriptTokenKind::IDENTIFIER && t[i].m_text == "ent" && is(i + 1u, ".") && t[i + 2u].m_kind == ScriptTokenKind::IDENTIFIER
                    && t[i + 2u].m_text == "v" && is(i + 3u, "[") && t[i + 4u].m_kind == ScriptTokenKind::STRING && is(i + 5u, "]") && is(i + 6u, "="))
                    entries.emplace_back(t[i + 4u].m_text, i + 7u);
            }
            return entries;
        }

        std::set<std::string> EffectKeys(const ScriptAnalysis& analysis)
        {
            std::set<std::string> keys;
            const auto& t = analysis.m_tokens;
            for (std::size_t i = 0u; i + 7u < t.size(); i++)
            {
                const auto is = [&t](const std::size_t at, const std::string_view text)
                {
                    return t[at].m_kind == ScriptTokenKind::PUNCTUATION && t[at].m_text == text;
                };
                if (t[i].m_kind == ScriptTokenKind::IDENTIFIER && t[i].m_text == "level" && is(i + 1u, ".") && t[i + 2u].m_kind == ScriptTokenKind::IDENTIFIER
                    && t[i + 2u].m_text == "_effect" && is(i + 3u, "[") && t[i + 4u].m_kind == ScriptTokenKind::STRING && is(i + 5u, "]") && is(i + 6u, "=")
                    && t[i + 7u].m_kind == ScriptTokenKind::IDENTIFIER && t[i + 7u].m_text == "loadfx")
                    keys.insert(t[i + 4u].m_text);
            }
            return keys;
        }

        std::optional<std::string> CheckCreateFxLines(const std::string_view text)
        {
            constexpr std::array PREFIXES{
                std::string_view("ent.v[ \"origin\" ] = ("),
                std::string_view("ent.v[ \"angles\" ] = ("),
                std::string_view("ent.v[ \"fxid\" ] = \""),
                std::string_view("ent.v[ \"delay\" ] = "),
                std::string_view("ent.v[ \"soundalias\" ] = \""),
                std::string_view("ent = maps\\mp\\_utility::createOneshotEffect( \""),
            };
            auto number = 0u;
            auto first = true;
            for (auto rest = text; !rest.empty();)
            {
                const auto end = rest.find('\n');
                auto line = rest.substr(0u, end);
                rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1u);
                number++;
                while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
                    line.remove_prefix(1u);
                while (!line.empty() && (line.back() == ' ' || line.back() == '\t' || line.back() == '\r'))
                    line.remove_suffix(1u);
                if (line.empty())
                    continue;
                if (first)
                {
                    if (line != CREATEFX_HEADER)
                        return std::format("its first line is not \"{}\"", CREATEFX_HEADER);
                    first = false;
                    continue;
                }
                if (line.starts_with("//") || line == "main()" || line == "{" || line == "}" || line == "ent = maps\\mp\\_createfx::createLoopSound();")
                    continue;
                if (std::ranges::any_of(PREFIXES,
                                        [line](const std::string_view prefix)
                                        {
                                            return line.starts_with(prefix);
                                        }))
                    continue;
                return std::format("line {} (\"{}\") is none of the forms the IW3 and IW4 client effect parsers read", number, line);
            }
            if (first)
                return std::string("it is empty");
            return std::nullopt;
        }

        std::optional<std::pair<std::string, std::size_t>> AfterLoadMain(const ScriptTranslationPlan& plan)
        {
            std::optional<std::pair<std::string, std::size_t>> start;
            auto calls = 0u;
            for (const auto& unit : plan.m_units)
            {
                const auto& t = unit.m_analysis.m_tokens;
                for (const auto& file : unit.m_analysis.m_files)
                {
                    if (file.m_include || file.m_developer || ScriptPathOf(file.m_path) != "maps/mp/_load.gsc" || file.m_function != "main")
                        continue;
                    calls++;
                    const auto last = file.m_last_token;
                    const auto statement = file.m_first_token == 0u || t[file.m_first_token - 1u].m_text == ";" || t[file.m_first_token - 1u].m_text == "{"
                                           || t[file.m_first_token - 1u].m_text == "}";
                    if (!statement || last + 5u >= t.size() || t[last + 3u].m_text != "(" || t[last + 4u].m_text != ")" || t[last + 5u].m_text != ";")
                        continue;
                    start.emplace(unit.m_path, t[last + 5u].m_offset + t[last + 5u].m_length);
                }
            }
            if (calls != 1u)
                return std::nullopt;
            return start;
        }

        std::optional<std::pair<std::string, std::size_t>> BeforeLoadMain(const ScriptTranslationPlan& plan)
        {
            std::optional<std::pair<std::string, std::size_t>> start;
            auto calls = 0u;
            for (const auto& unit : plan.m_units)
            {
                const auto& t = unit.m_analysis.m_tokens;
                for (const auto& file : unit.m_analysis.m_files)
                {
                    if (file.m_include || file.m_developer || ScriptPathOf(file.m_path) != "maps/mp/_load.gsc" || file.m_function != "main")
                        continue;
                    calls++;
                    const auto last = file.m_last_token;
                    const auto statement = file.m_first_token == 0u || t[file.m_first_token - 1u].m_text == ";" || t[file.m_first_token - 1u].m_text == "{"
                                           || t[file.m_first_token - 1u].m_text == "}";
                    if (!statement || last + 5u >= t.size() || t[last + 3u].m_text != "(" || t[last + 4u].m_text != ")" || t[last + 5u].m_text != ";")
                        continue;
                    start.emplace(unit.m_path, t[file.m_first_token].m_offset);
                }
            }
            if (calls != 1u)
                return std::nullopt;
            return start;
        }

        void PlanGlobalEffects(
            const std::vector<MapEntity>& entities, const std::string& path, ScriptCache& cache, ScriptCache& destination, ScriptTranslationPlan& plan)
        {
            std::vector<std::string> targetnames;
            auto structs = 0u;
            for (const auto& entity : entities)
            {
                const auto* classname = entity.Last("classname");
                const auto* targetname = entity.Last("targetname");
                if (!classname || *classname != SCRIPT_STRUCT_CLASSNAME || !targetname)
                    continue;
                if (std::ranges::find(targetnames, *targetname) == targetnames.end())
                    targetnames.emplace_back(*targetname);
            }
            if (targetnames.empty())
                return;

            std::optional<GlobalEffectTable> source;
            std::optional<std::string> sourceProblem;
            if (const auto* script = cache.Get(std::string(IW3_GLOBAL_EFFECTS_SCRIPT)))
            {
                if (auto evaluated = EvaluateGlobalEffects(script->m_text))
                    source = std::move(*evaluated);
                else
                    sourceProblem = std::format("its {} can't be evaluated: {}", IW3_GLOBAL_EFFECTS_SCRIPT, evaluated.error());
            }
            std::optional<GlobalEffectTable> native;
            std::optional<std::string> nativeProblem;
            if (const auto* script = destination.Get(std::string(IW4_GLOBAL_EFFECTS_SCRIPT)))
            {
                if (auto evaluated = EvaluateGlobalEffects(script->m_text))
                    native = std::move(*evaluated);
                else
                    nativeProblem = std::format("IW4's {} can't be evaluated: {}", IW4_GLOBAL_EFFECTS_SCRIPT, evaluated.error());
            }

            const auto names = [](const std::optional<GlobalEffectTable>& table, const std::string& targetname)
            {
                return table && std::ranges::any_of(table->m_effects,
                                                    [&targetname](const GlobalEffect& effect)
                                                    {
                                                        return effect.m_targetname == targetname;
                                                    });
            };
            std::vector<std::string> claims;
            for (const auto& targetname : targetnames)
            {
                if (names(source, targetname) || names(native, targetname))
                    claims.emplace_back(targetname);
            }
            auto selected = source ? SelectGlobalEffects(*source, targetnames) : GlobalEffectTable{};
            if (claims.empty() && !sourceProblem && !nativeProblem)
                return;

            for (const auto& entity : entities)
            {
                const auto* classname = entity.Last("classname");
                const auto* targetname = entity.Last("targetname");
                if (classname && *classname == SCRIPT_STRUCT_CLASSNAME && targetname && std::ranges::find(claims, *targetname) != claims.end())
                    structs++;
            }

            const auto refuse = [&](const std::string& reason)
            {
                plan.m_issues.emplace_back(MakeIssue(ScriptIssueKind::LIFECYCLE_SERVICE,
                                                     path,
                                                     "main",
                                                     0u,
                                                     "global effects",
                                                     false,
                                                     std::format("{} of its script structs need IW3's global effects service, which IW3's _load starts: {}",
                                                                 structs,
                                                                 reason)));
            };
            if (sourceProblem)
                return refuse(*sourceProblem);
            if (nativeProblem)
                return refuse(*nativeProblem);
            if (!source && !selected.m_effects.empty())
                return refuse(std::format("no source zone holds {}", IW3_GLOBAL_EFFECTS_SCRIPT));
            if (!native)
                return refuse(std::format("the destination holds no {}, whose table IW4's _load applies to the same structs", IW4_GLOBAL_EFFECTS_SCRIPT));
            if (!selected.m_effects.empty())
            {
                const auto* runtime = cache.Get(std::string(IW3_GLOBAL_EFFECTS_SCRIPT));
                if (auto checked = CheckIw3GlobalEffectsRuntime(runtime->m_text); !checked)
                    return refuse(std::format("its {}: {}", IW3_GLOBAL_EFFECTS_SCRIPT, checked.error()));
            }

            for (const auto& unit : plan.m_units)
            {
                for (const auto& token : unit.m_analysis.m_tokens)
                {
                    if (token.m_kind != ScriptTokenKind::STRING)
                        continue;
                    const auto claimed = std::ranges::find_if(claims,
                                                              [&token](const std::string& claim)
                                                              {
                                                                  return SameKey(token.m_text, claim);
                                                              });
                    if (claimed != claims.end())
                    {
                        return refuse(std::format("the script \"{}\" names \"{}\" on line {}, a targetname the service takes from IW4's _global_fx",
                                                  unit.m_path,
                                                  token.m_text,
                                                  token.m_line));
                    }
                }
            }

            const auto start = BeforeLoadMain(plan);
            if (!start)
                return refuse("the service starts before maps/mp/_load.gsc::main, and its scripts don't call that once as a statement of its own");

            plan.m_iw3_global_effects = true;
            plan.m_global_effects = std::move(selected);
            plan.m_global_effect_claims = std::move(claims);
            plan.m_global_effect_structs = structs;
            plan.m_global_effects_unit = start->first;
            plan.m_global_effects_init_offset = start->second;
        }

        void PlanOldSchoolPickups(const std::vector<MapEntity>& entities, const std::string& path, ScriptCache& cache, ScriptTranslationPlan& plan)
        {
            auto count = 0u;
            for (const auto& entity : entities)
            {
                const auto* targetname = entity.Last("targetname");
                if (targetname && SameKey(*targetname, IW3_OLDSCHOOL_TARGETNAME))
                    count++;
            }
            if (count == 0u)
                return;

            const auto refuse = [&](const std::string& reason)
            {
                plan.m_issues.emplace_back(
                    MakeIssue(ScriptIssueKind::LIFECYCLE_SERVICE,
                              path,
                              "main",
                              0u,
                              "oldschool",
                              false,
                              std::format("{} of its entities are old-school pickups, which IW3's _oldschool deletes unless old-school mode is on: {}", count, reason)));
            };

            const auto* script = cache.Get(std::string(IW3_OLDSCHOOL_SCRIPT));
            if (!script)
                return refuse(std::format("no source zone holds {}", IW3_OLDSCHOOL_SCRIPT));
            if (auto error = CheckIw3OldSchoolScript(script->m_text))
                return refuse(std::format("its {}: {}", IW3_OLDSCHOOL_SCRIPT, *error));

            const auto start = AfterLoadMain(plan);
            if (!start)
                return refuse("IW4x deletes them after maps/mp/_load.gsc::main, and its scripts don't call that once as a statement of its own");

            plan.m_iw3_oldschool_pickups = true;
            plan.m_oldschool_pickups = count;
            plan.m_oldschool_unit = start->first;
            plan.m_oldschool_offset = start->second;
        }

        void PlanDestructibles(const std::vector<MapEntity>& entities, const std::string& path, ScriptCache& cache, ScriptTranslationPlan& plan)
        {
            std::set<std::string> types;
            auto count = 0u;
            auto untyped = 0u;
            for (const auto& entity : entities)
            {
                const auto* targetname = entity.Last("targetname");
                if (!targetname)
                    continue;
                if (SameKey(*targetname, IW3_DELETE_ON_LOAD_TARGETNAME))
                {
                    count++;
                    continue;
                }
                if (!SameKey(*targetname, IW3_DESTRUCTIBLE_TARGETNAME))
                    continue;
                count++;
                if (const auto* type = entity.Last("destructible_type"))
                    types.insert(*type);
                else
                    untyped++;
            }
            if (count == 0u)
                return;

            const auto refuse = [&](const std::string& reason)
            {
                plan.m_issues.emplace_back(
                    MakeIssue(ScriptIssueKind::LIFECYCLE_SERVICE,
                              path,
                              "main",
                              0u,
                              "destructibles",
                              false,
                              std::format("{} of its entities need IW3's destructibles service, which IW3's _load starts: {}", count, reason)));
            };
            if (untyped > 0u)
                return refuse(std::format("{} of its entities named \"{}\" have no destructible_type", untyped, IW3_DESTRUCTIBLE_TARGETNAME));

            const auto runtimePath = std::string(IW3_DESTRUCTIBLE_RUNTIME);
            const auto* runtime = cache.Get(runtimePath);
            if (!runtime)
                return refuse(std::format("no source zone holds {}", runtimePath));
            if (auto checked = CheckIw3DestructibleRuntime(runtime->m_text); !checked)
                return refuse(std::format("its {}: {}", runtimePath, checked.error()));

            const auto typesPath = std::string(IW3_DESTRUCTIBLE_TYPES);
            const auto* typesScript = cache.Get(typesPath);
            if (!typesScript)
                return refuse(std::format("no source zone holds {}", typesPath));
            auto evaluated = EvaluateIw3DestructibleTypes(typesScript->m_text, std::vector<std::string>(types.begin(), types.end()));
            if (!evaluated)
                return refuse(std::format("its {} can't be evaluated: {}", typesPath, evaluated.error()));

            const auto start = AfterLoadMain(plan);
            if (!start)
                return refuse("the service starts after maps/mp/_load.gsc::main, and its scripts don't call that once as a statement of its own");

            plan.m_iw3_destructibles = true;
            plan.m_destructible_types = std::move(*evaluated);
            plan.m_destructible_entities = count;
            plan.m_destructible_unit = start->first;
            plan.m_destructible_init_offset = start->second;
        }

        void LifecycleIssues(const std::vector<MapEntity>& entities, const std::string& path, SharedCorrespondence& shared, std::vector<ScriptIssue>& issues)
        {
            for (const auto& service : Iw3LifecycleServices())
            {
                auto count = 0u;
                for (const auto& entity : entities)
                {
                    const auto* targetname = entity.Last("targetname");
                    const auto named = targetname
                                       && std::ranges::any_of(service.m_targetnames,
                                                              [targetname](const std::string_view name)
                                                              {
                                                                  return SameKey(*targetname, name);
                                                              });
                    const auto keyed = std::ranges::any_of(service.m_keys,
                                                           [&entity](const std::string_view key)
                                                           {
                                                               return entity.Last(key) != nullptr;
                                                           });
                    if (named || keyed)
                        count++;
                }
                if (count == 0u)
                    continue;
                std::optional<std::string> reason;
                for (const auto& [sourceFunction, destinationFunction] : service.m_functions)
                {
                    reason = shared.Check(std::string(sourceFunction.m_path),
                                          std::string(sourceFunction.m_function),
                                          std::string(destinationFunction.m_path),
                                          std::string(destinationFunction.m_function));
                    if (reason)
                        break;
                }
                if (!reason)
                    continue;
                issues.emplace_back(MakeIssue(
                    ScriptIssueKind::LIFECYCLE_SERVICE,
                    path,
                    "main",
                    0u,
                    std::string(service.m_name),
                    false,
                    std::format("{} of its entities need IW3's {} service, which IW3's _load starts and whose IW4 correspondence is not established: {}",
                                count,
                                service.m_name,
                                *reason)));
            }
        }
    } // namespace

    std::string_view ScriptIssueKindName(const ScriptIssueKind kind)
    {
        switch (kind)
        {
        case ScriptIssueKind::READ_FAILURE:
            return "read";
        case ScriptIssueKind::MISSING_SCRIPT:
            return "missingScript";
        case ScriptIssueKind::MISSING_FUNCTION:
            return "missingFunction";
        case ScriptIssueKind::UNKNOWN_CALL:
            return "unknownCall";
        case ScriptIssueKind::IW3_ONLY_BUILTIN:
            return "iw3OnlyBuiltin";
        case ScriptIssueKind::UNESTABLISHED_BUILTIN:
            return "unestablishedBuiltin";
        case ScriptIssueKind::ADAPTATION:
            return "adaptation";
        case ScriptIssueKind::SHARED_FUNCTION:
            return "sharedFunction";
        case ScriptIssueKind::SHARED_INCLUDE:
            return "sharedInclude";
        case ScriptIssueKind::CREATEFX_FORMAT:
            return "createfxFormat";
        case ScriptIssueKind::COMPUTED_REFERENCE:
            return "computedReference";
        case ScriptIssueKind::UNCONVERTED_REFERENCE:
            return "unconvertedReference";
        case ScriptIssueKind::TEAM_VALUE:
            return "teamValue";
        case ScriptIssueKind::LIFECYCLE_SERVICE:
            return "lifecycleService";
        }
        return "unknown";
    }

    std::string DescribeScriptIssue(const ScriptIssue& issue)
    {
        auto where = issue.m_line == 0u ? std::format("the script \"{}\"", issue.m_path) : std::format("the script \"{}\" line {}", issue.m_path, issue.m_line);
        return std::format("{}: {}", where, issue.m_detail);
    }

    ScriptGraph DiagnoseScriptGraph(const std::string& rootPath, const ScriptSourceLookup& lookup)
    {
        ScriptGraph result;
        ScriptCache cache(lookup);
        Graph graph;
        const auto sourceMap = BaseName(rootPath);

        std::deque<std::string> pending{rootPath};
        std::set<std::string> seen;
        while (!pending.empty())
        {
            const auto path = pending.front();
            pending.pop_front();
            if (!seen.insert(path).second)
                continue;
            const auto* script = cache.Get(path);
            if (!script)
            {
                result.m_issues.emplace_back(MakeIssue(ScriptIssueKind::MISSING_SCRIPT, path, {}, 0u, path, false, "no source zone holds it"));
                continue;
            }
            result.m_scripts.emplace_back(path);
            if (script->m_map_zone)
                result.m_map_zone_scripts.emplace_back(path);
            if (!script->m_analysis)
            {
                result.m_issues.emplace_back(MakeIssue(ScriptIssueKind::READ_FAILURE, path, {}, 0u, path, false, script->m_error));
                continue;
            }
            const auto& analysis = *script->m_analysis;
            const auto spans = DeveloperSpans(analysis);
            result.m_functions += static_cast<unsigned>(analysis.m_functions.size());
            for (const auto& function : analysis.m_functions)
                graph.m_edges[Node{path, function}];

            for (const auto& file : analysis.m_files)
            {
                const auto target = ScriptPathOf(file.m_path);
                pending.emplace_back(target);
                if (file.m_include)
                    continue;
                const auto developer = file.m_developer || InSpans(spans, file.m_first_token);
                const auto* targetScript = cache.Get(target);
                if (!targetScript)
                {
                    result.m_issues.emplace_back(MakeIssue(ScriptIssueKind::MISSING_SCRIPT,
                                                           path,
                                                           file.m_caller,
                                                           file.m_line,
                                                           target,
                                                           developer,
                                                           std::format("names \"{}\", which no source zone holds", target)));
                    continue;
                }
                if (targetScript->m_analysis && !Defines(targetScript, file.m_function))
                {
                    result.m_issues.emplace_back(MakeIssue(ScriptIssueKind::MISSING_FUNCTION,
                                                           path,
                                                           file.m_caller,
                                                           file.m_line,
                                                           file.m_function,
                                                           developer,
                                                           std::format("names {}::{}, which that script doesn't define", target, file.m_function)));
                    continue;
                }
                if (!developer && !file.m_caller.empty() && !IsDevelopmentEntryPoint(target, file.m_function))
                    graph.m_edges[Node{path, file.m_caller}].emplace_back(target, file.m_function);
            }

            for (const auto& call : analysis.m_calls)
            {
                const auto developer = call.m_developer || InSpans(spans, call.m_name_token);
                if (const auto resolved = ResolveUnqualified(cache, *script, call.m_name))
                {
                    if (!developer && !call.m_caller.empty() && !IsDevelopmentEntryPoint(*resolved, call.m_name))
                        graph.m_edges[Node{path, call.m_caller}].emplace_back(*resolved, call.m_name);
                    continue;
                }
                if (call.m_pointer)
                {
                    result.m_issues.emplace_back(MakeIssue(ScriptIssueKind::UNKNOWN_CALL,
                                                           path,
                                                           call.m_caller,
                                                           call.m_line,
                                                           call.m_name,
                                                           developer,
                                                           std::format("points to {}, which nothing defines", call.m_name)));
                    continue;
                }
                const auto rule = Iw3BuiltinRule(call.m_name, call.m_method);
                const auto builtinDeveloper = developer || IsIw3DeveloperBuiltin(call.m_name, call.m_method);
                switch (rule.m_correspondence)
                {
                case BuiltinCorrespondence::SAME:
                case BuiltinCorrespondence::ADAPTED:
                    break;
                case BuiltinCorrespondence::IW3_ONLY:
                    result.m_issues.emplace_back(
                        MakeIssue(ScriptIssueKind::IW3_ONLY_BUILTIN,
                                  path,
                                  call.m_caller,
                                  call.m_line,
                                  call.m_name,
                                  builtinDeveloper,
                                  std::format("calls the {} {}, which IW3 defines and IW4 doesn't", call.m_method ? "method" : "function", call.m_name)));
                    break;
                case BuiltinCorrespondence::UNESTABLISHED:
                    result.m_issues.emplace_back(MakeIssue(
                        ScriptIssueKind::UNESTABLISHED_BUILTIN,
                        path,
                        call.m_caller,
                        call.m_line,
                        call.m_name,
                        builtinDeveloper,
                        std::format("calls the {} {}, whose IW4 correspondence is not established", call.m_method ? "method" : "function", call.m_name)));
                    break;
                case BuiltinCorrespondence::UNKNOWN:
                    result.m_issues.emplace_back(MakeIssue(ScriptIssueKind::UNKNOWN_CALL,
                                                           path,
                                                           call.m_caller,
                                                           call.m_line,
                                                           call.m_name,
                                                           developer,
                                                           std::format("calls {}, which neither the script, its includes nor IW3 define", call.m_name)));
                    break;
                }
            }
            ReferenceIssues(path, analysis, spans, sourceMap, result.m_issues, nullptr, nullptr);
        }

        graph.Reach(Node{rootPath, "main"});
        result.m_multiplayer_functions = static_cast<unsigned>(graph.m_reachable.size());
        MarkMultiplayer(result.m_issues, graph);
        return result;
    }

    ScriptTranslationPlan PlanScriptTranslation(const ScriptTranslationInput& input)
    {
        ScriptTranslationPlan plan;
        ScriptCache cache(input.m_lookup);
        ScriptCache destinationCache(input.m_destination);
        SharedCorrespondence shared(cache, destinationCache);
        Graph graph;

        std::deque<std::string> pending{input.m_root_path};
        std::set<std::string> seen;
        while (!pending.empty())
        {
            const auto path = pending.front();
            pending.pop_front();
            if (!seen.insert(path).second)
                continue;
            const auto* script = cache.Get(path);
            if (!script)
            {
                plan.m_issues.emplace_back(MakeIssue(ScriptIssueKind::MISSING_SCRIPT, path, {}, 0u, path, false, "no source zone holds it"));
                continue;
            }
            if (!script->m_analysis)
            {
                plan.m_issues.emplace_back(MakeIssue(ScriptIssueKind::READ_FAILURE, path, {}, 0u, path, false, script->m_error));
                continue;
            }
            ScriptUnit unit;
            unit.m_path = path;
            unit.m_text = script->m_text;
            unit.m_analysis = *script->m_analysis;
            unit.m_createfx = path.starts_with("maps/createfx/") && std::string_view(unit.m_text).find(CREATEFX_HEADER) != std::string_view::npos;
            for (const auto& file : unit.m_analysis.m_files)
            {
                const auto target = ScriptPathOf(file.m_path);
                if (const auto* targetScript = cache.Get(target); targetScript && targetScript->m_map_zone)
                    pending.emplace_back(target);
            }
            plan.m_units.emplace_back(std::move(unit));
        }

        std::set<std::string> effectKeys;
        for (const auto& unit : plan.m_units)
            effectKeys.merge(EffectKeys(unit.m_analysis));
        ResolveLevelValues(plan.m_units);

        for (auto& unit : plan.m_units)
        {
            const auto* script = cache.Get(unit.m_path);
            auto& analysis = unit.m_analysis;
            const auto spans = DeveloperSpans(analysis);
            for (const auto& function : analysis.m_functions)
                graph.m_edges[Node{unit.m_path, function}];

            std::set<std::string> sharedIncludes;
            for (const auto& file : analysis.m_files)
            {
                const auto target = ScriptPathOf(file.m_path);
                const auto* targetScript = cache.Get(target);
                const auto developer = file.m_developer || InSpans(spans, file.m_first_token);
                if (!targetScript)
                {
                    plan.m_issues.emplace_back(MakeIssue(ScriptIssueKind::MISSING_SCRIPT,
                                                         unit.m_path,
                                                         file.m_caller,
                                                         file.m_line,
                                                         target,
                                                         developer,
                                                         std::format("names \"{}\", which no source zone holds", target)));
                    Locate(plan.m_issues, file.m_first_token, false);
                    continue;
                }
                if (file.m_include)
                {
                    if (targetScript->m_map_zone)
                        continue;
                    sharedIncludes.insert(target);
                    const auto* included = destinationCache.Get(target);
                    if (!included || !included->m_analysis)
                    {
                        plan.m_issues.emplace_back(MakeIssue(ScriptIssueKind::SHARED_INCLUDE,
                                                             unit.m_path,
                                                             {},
                                                             file.m_line,
                                                             target,
                                                             false,
                                                             std::format("includes the shared script \"{}\", which IW4 doesn't hold", target)));
                        continue;
                    }
                    for (const auto& function : analysis.m_functions)
                    {
                        if (!Defines(included, function))
                            continue;
                        plan.m_issues.emplace_back(MakeIssue(ScriptIssueKind::SHARED_INCLUDE,
                                                             unit.m_path,
                                                             function,
                                                             file.m_line,
                                                             target,
                                                             false,
                                                             std::format("defines {}, which IW4's \"{}\" it includes defines too", function, target)));
                    }
                    continue;
                }
                if (targetScript->m_map_zone)
                {
                    if (!Defines(targetScript, file.m_function))
                    {
                        plan.m_issues.emplace_back(MakeIssue(ScriptIssueKind::MISSING_FUNCTION,
                                                             unit.m_path,
                                                             file.m_caller,
                                                             file.m_line,
                                                             file.m_function,
                                                             developer,
                                                             std::format("names {}::{}, which that script doesn't define", target, file.m_function)));
                        Locate(plan.m_issues, file.m_first_token, false);
                    }
                    else if (!developer && !file.m_caller.empty())
                        graph.m_edges[Node{unit.m_path, file.m_caller}].emplace_back(target, file.m_function);
                    continue;
                }

                plan.m_shared_calls++;
                const auto destinationDefines = Defines(destinationCache.Get(target), file.m_function);
                const auto* rule = Iw3SharedFunctionRule(target, file.m_function);
                if (rule && rule->m_use == SharedFunctionUse::CALL)
                {
                    plan.m_supported_shared_calls++;
                    continue;
                }
                if (rule && rule->m_use == SharedFunctionUse::CREATEFX_CLIENT_FORMAT && unit.m_createfx)
                {
                    plan.m_supported_shared_calls++;
                    const auto& t = analysis.m_tokens;
                    const auto separator = file.m_last_token + 1u;
                    unit.m_edits.emplace_back(
                        t[file.m_first_token].m_offset, t[separator].m_offset + t[separator].m_length - t[file.m_first_token].m_offset, "");
                    continue;
                }
                if (rule)
                {
                    plan.m_issues.emplace_back(
                        MakeIssue(ScriptIssueKind::SHARED_FUNCTION,
                                  unit.m_path,
                                  file.m_caller,
                                  file.m_line,
                                  std::format("{}::{}", target, file.m_function),
                                  developer,
                                  std::format("names {}::{}, which only a createfx file in IW4's client format may name", target, file.m_function)));
                    Locate(plan.m_issues, file.m_first_token, destinationDefines);
                    continue;
                }
                if (auto reason = shared.Check(target, file.m_function))
                {
                    plan.m_issues.emplace_back(MakeIssue(
                        ScriptIssueKind::SHARED_FUNCTION,
                        unit.m_path,
                        file.m_caller,
                        file.m_line,
                        std::format("{}::{}", target, file.m_function),
                        developer,
                        std::format("names the shared function {}::{}, whose IW4 correspondence is not established: {}", target, file.m_function, *reason)));
                    Locate(plan.m_issues, file.m_first_token, destinationDefines);
                    continue;
                }
                plan.m_supported_shared_calls++;
            }

            for (const auto& call : analysis.m_calls)
            {
                const auto developer = call.m_developer || InSpans(spans, call.m_name_token);
                if (Defines(script, call.m_name))
                {
                    if (!developer && !call.m_caller.empty())
                        graph.m_edges[Node{unit.m_path, call.m_caller}].emplace_back(unit.m_path, call.m_name);
                    continue;
                }
                const auto included = ResolveIncluded(cache, analysis, call.m_name);
                const auto destinationIncluded = ResolveIncluded(destinationCache, analysis, call.m_name);
                if (included && !sharedIncludes.contains(*included))
                {
                    if (!developer && !call.m_caller.empty())
                        graph.m_edges[Node{unit.m_path, call.m_caller}].emplace_back(*included, call.m_name);
                    continue;
                }
                if (included || (destinationIncluded && sharedIncludes.contains(*destinationIncluded)))
                {
                    plan.m_shared_calls++;
                    std::optional<std::string> reason;
                    if (!included)
                        reason = std::format("IW4's \"{}\" defines {}, which IW3 resolves to a builtin", *destinationIncluded, call.m_name);
                    else if (!destinationIncluded)
                        reason = std::format("IW4's includes of the script don't define {}", call.m_name);
                    else
                        reason = shared.Check(*included, call.m_name, *destinationIncluded, call.m_name);
                    if (reason)
                    {
                        plan.m_issues.emplace_back(MakeIssue(ScriptIssueKind::SHARED_FUNCTION,
                                                             unit.m_path,
                                                             call.m_caller,
                                                             call.m_line,
                                                             call.m_name,
                                                             developer,
                                                             std::format("calls {}, whose IW4 correspondence is not established: {}", call.m_name, *reason)));
                        Locate(plan.m_issues, call.m_name_token, destinationIncluded.has_value());
                    }
                    else
                        plan.m_supported_shared_calls++;
                    continue;
                }
                if (call.m_pointer)
                {
                    plan.m_issues.emplace_back(MakeIssue(ScriptIssueKind::UNKNOWN_CALL,
                                                         unit.m_path,
                                                         call.m_caller,
                                                         call.m_line,
                                                         call.m_name,
                                                         developer,
                                                         std::format("points to {}, which neither the script nor its includes define", call.m_name)));
                    Locate(plan.m_issues, call.m_name_token, false);
                    continue;
                }

                plan.m_builtin_calls++;
                const auto rule = Iw3BuiltinRule(call.m_name, call.m_method);
                const auto builtinDeveloper = developer || IsIw3DeveloperBuiltin(call.m_name, call.m_method);
                switch (rule.m_correspondence)
                {
                case BuiltinCorrespondence::SAME:
                    plan.m_supported_builtin_calls++;
                    break;
                case BuiltinCorrespondence::ADAPTED:
                {
                    auto edits = AdaptBuiltinCall(analysis, call);
                    if (!edits)
                    {
                        plan.m_issues.emplace_back(MakeIssue(
                            ScriptIssueKind::ADAPTATION, unit.m_path, call.m_caller, call.m_line, call.m_name, builtinDeveloper, std::move(edits.error())));
                        Locate(plan.m_issues, call.m_name_token, false);
                        break;
                    }
                    plan.m_supported_builtin_calls++;
                    unit.m_edits.insert(unit.m_edits.end(), edits->begin(), edits->end());
                    break;
                }
                case BuiltinCorrespondence::IW3_ONLY:
                    plan.m_issues.emplace_back(
                        MakeIssue(ScriptIssueKind::IW3_ONLY_BUILTIN,
                                  unit.m_path,
                                  call.m_caller,
                                  call.m_line,
                                  call.m_name,
                                  builtinDeveloper,
                                  std::format("calls the {} {}, which IW3 defines and IW4 doesn't", call.m_method ? "method" : "function", call.m_name)));
                    Locate(plan.m_issues, call.m_name_token, false);
                    break;
                case BuiltinCorrespondence::UNESTABLISHED:
                    plan.m_issues.emplace_back(MakeIssue(
                        ScriptIssueKind::UNESTABLISHED_BUILTIN,
                        unit.m_path,
                        call.m_caller,
                        call.m_line,
                        call.m_name,
                        builtinDeveloper,
                        std::format("calls the {} {}, whose IW4 correspondence is not established", call.m_method ? "method" : "function", call.m_name)));
                    Locate(plan.m_issues, call.m_name_token, true);
                    break;
                case BuiltinCorrespondence::UNKNOWN:
                    plan.m_issues.emplace_back(MakeIssue(ScriptIssueKind::UNKNOWN_CALL,
                                                         unit.m_path,
                                                         call.m_caller,
                                                         call.m_line,
                                                         call.m_name,
                                                         developer,
                                                         std::format("calls {}, which neither the script, its includes nor IW3 define", call.m_name)));
                    Locate(plan.m_issues, call.m_name_token, false);
                    break;
                }
            }

            if (unit.m_createfx)
            {
                if (auto error = CheckCreateFxLines(unit.m_text))
                    plan.m_issues.emplace_back(MakeIssue(ScriptIssueKind::CREATEFX_FORMAT, unit.m_path, {}, 0u, unit.m_path, false, std::move(*error)));
                for (const auto& entry : CreateFxValues(analysis))
                {
                    const auto& value = analysis.m_tokens[entry.m_value_token];
                    if (entry.m_key == "soundalias" && value.m_kind == ScriptTokenKind::STRING)
                    {
                        ScriptAssetReference reference{
                            ScriptAssetKind::SOUND, "createfx", value.m_line, value.m_text, entry.m_value_token, entry.m_value_token};
                        reference.m_caller = "main";
                        analysis.m_references.emplace_back(std::move(reference));
                    }
                    else if (entry.m_key == "fxid" && value.m_kind == ScriptTokenKind::STRING && !effectKeys.contains(value.m_text))
                    {
                        plan.m_issues.emplace_back(
                            MakeIssue(ScriptIssueKind::CREATEFX_FORMAT,
                                      unit.m_path,
                                      "main",
                                      value.m_line,
                                      value.m_text,
                                      false,
                                      std::format("places the effect \"{}\", which no level._effect of its map's scripts loads", value.m_text)));
                    }
                }
                const auto newline = unit.m_text.find('\n');
                auto at = newline == std::string::npos ? unit.m_text.size() : newline;
                if (at > 0u && unit.m_text[at - 1u] == '\r')
                    at--;
                unit.m_edits.emplace_back(at, 0u, std::string(CREATEFX_INCLUDES));
            }

            ReferenceIssues(unit.m_path, analysis, spans, input.m_source_map, plan.m_issues, &plan.m_references, &plan.m_rewritable_references);

            for (const auto& value : analysis.m_game_values)
            {
                if (value.m_key != "allies" && value.m_key != "axis")
                    continue;
                const auto team = [&value, &unit](std::string detail)
                {
                    auto issue =
                        MakeIssue(ScriptIssueKind::TEAM_VALUE, unit.m_path, value.m_caller, value.m_line, value.m_value, value.m_developer, std::move(detail));
                    issue.m_token = value.m_value_token;
                    issue.m_compiles = true;
                    return issue;
                };
                if (!input.m_soldier_types)
                {
                    plan.m_issues.emplace_back(
                        team(std::format(R"(sets game["{}"], and IW3 dresses its teams by mp/mapsTable.csv, which no source zone holds)", value.m_key)));
                    continue;
                }
                const auto& soldierType = value.m_key == "allies" ? input.m_soldier_types->first : input.m_soldier_types->second;
                auto set = Iw4xCharacterSet(value.m_key, Lower(value.m_value), soldierType);
                if (!set)
                {
                    plan.m_issues.emplace_back(team(std::format(R"(sets game["{}"] to "{}": {})", value.m_key, value.m_value, set.error())));
                    continue;
                }
                if (!DefinesCharacterSet(destinationCache, *set))
                {
                    plan.m_issues.emplace_back(
                        team(std::format(R"(sets game["{}"] to "{}", whose IW4x character set "{}" the destination's _teams doesn't define)",
                                         value.m_key,
                                         value.m_value,
                                         *set)));
                    continue;
                }
                const auto& token = analysis.m_tokens[value.m_value_token];
                unit.m_edits.emplace_back(token.m_offset, token.m_length, std::format("\"{}\"", *set));
                plan.m_iw3_character_sets = true;
            }
        }

        auto loads = false;
        for (const auto& unit : plan.m_units)
        {
            loads = loads
                    || std::ranges::any_of(unit.m_analysis.m_files,
                                           [](const ScriptFileReference& file)
                                           {
                                               return !file.m_include && ScriptPathOf(file.m_path) == "maps/mp/_load.gsc" && file.m_function == "main";
                                           });
        }
        if (loads && input.m_entities)
        {
            LifecycleIssues(*input.m_entities, input.m_root_path, shared, plan.m_issues);
            PlanDestructibles(*input.m_entities, input.m_root_path, cache, plan);
            PlanGlobalEffects(*input.m_entities, input.m_root_path, cache, destinationCache, plan);
            PlanOldSchoolPickups(*input.m_entities, input.m_root_path, cache, plan);
        }
        else if (loads)
        {
            plan.m_issues.emplace_back(
                MakeIssue(ScriptIssueKind::LIFECYCLE_SERVICE,
                          input.m_root_path,
                          "main",
                          0u,
                          "entities",
                          false,
                          "it enters the multiplayer lifecycle, and no source zone holds its map's entities, whose services that lifecycle sets up"));
        }

        graph.Reach(Node{input.m_root_path, "main"});
        MarkMultiplayer(plan.m_issues, graph);
        plan.m_unestablished_builtins.assign(shared.m_unestablished.begin(), shared.m_unestablished.end());
        for (const auto& unit : plan.m_units)
        {
            for (const auto& reference : unit.m_analysis.m_references)
            {
                if (reference.m_kind != ScriptAssetKind::VISION || reference.m_function != "visionsetnaked" || !reference.m_name || reference.m_developer)
                    continue;
                if (!graph.m_reachable.contains(Node{unit.m_path, reference.m_caller}))
                    continue;
                if (std::ranges::find(plan.m_naked_visions, *reference.m_name) == plan.m_naked_visions.end())
                    plan.m_naked_visions.emplace_back(*reference.m_name);
            }
        }

        std::map<std::string, std::set<std::pair<std::size_t, std::size_t>>> removals;
        std::set<Node> removedFunctions;
        std::vector<ScriptIssue> remaining;
        for (auto& issue : plan.m_issues)
        {
            const auto mandatory = issue.m_kind == ScriptIssueKind::LIFECYCLE_SERVICE || issue.m_kind == ScriptIssueKind::CREATEFX_FORMAT
                                   || issue.m_kind == ScriptIssueKind::SHARED_INCLUDE || issue.m_kind == ScriptIssueKind::READ_FAILURE
                                   || issue.m_token == ScriptIssue::NO_TOKEN;
            if (mandatory)
            {
                issue.m_multiplayer = true;
                remaining.emplace_back(std::move(issue));
                continue;
            }
            const auto unit = std::ranges::find(plan.m_units, issue.m_path, &ScriptUnit::m_path);
            if (issue.m_developer && unit != plan.m_units.end())
            {
                if (const auto block = DeveloperBlock(unit->m_analysis, issue.m_token))
                {
                    removals[issue.m_path].insert(*block);
                    plan.m_excluded_developer.emplace_back(std::move(issue));
                    continue;
                }
            }
            if (!issue.m_multiplayer && issue.m_compiles)
            {
                plan.m_unreached.emplace_back(std::move(issue));
                continue;
            }
            if (!issue.m_multiplayer && !issue.m_developer && !issue.m_caller.empty() && unit != plan.m_units.end()
                && !graph.m_reachable.contains(Node{issue.m_path, issue.m_caller}))
            {
                removedFunctions.insert(Node{issue.m_path, issue.m_caller});
                plan.m_removed_unreached.emplace_back(std::move(issue));
                continue;
            }
            remaining.emplace_back(std::move(issue));
        }
        plan.m_issues = std::move(remaining);

        for (auto changed = !removedFunctions.empty(); changed;)
        {
            changed = false;
            for (const auto& unit : plan.m_units)
            {
                const auto& analysis = unit.m_analysis;
                const auto visit = [&](const std::string& caller, const std::size_t token, const Node& target)
                {
                    if (!removedFunctions.contains(target) || caller.empty() || removedFunctions.contains(Node{unit.m_path, caller}))
                        return;
                    if (const auto block = DeveloperBlock(analysis, token))
                    {
                        changed = removals[unit.m_path].insert(*block).second || changed;
                        return;
                    }
                    removedFunctions.insert(Node{unit.m_path, caller});
                    changed = true;
                };
                for (const auto& call : analysis.m_calls)
                {
                    if (Defines(cache.Get(unit.m_path), call.m_name))
                        visit(call.m_caller, call.m_name_token, Node{unit.m_path, call.m_name});
                    else if (const auto included = ResolveIncluded(cache, analysis, call.m_name))
                        visit(call.m_caller, call.m_name_token, Node{*included, call.m_name});
                }
                for (const auto& file : analysis.m_files)
                {
                    if (!file.m_include)
                        visit(file.m_caller, file.m_first_token, Node{ScriptPathOf(file.m_path), file.m_function});
                }
            }
        }
        for (const auto& [path, function] : removedFunctions)
        {
            const auto unit = std::ranges::find(plan.m_units, path, &ScriptUnit::m_path);
            if (unit == plan.m_units.end())
                continue;
            if (const auto range = FunctionTokens(unit->m_analysis, function))
                removals[path].insert(*range);
        }

        for (auto& unit : plan.m_units)
        {
            const auto found = removals.find(unit.m_path);
            if (found == removals.end())
                continue;
            const auto& t = unit.m_analysis.m_tokens;
            const auto inside = [&found](const std::size_t token)
            {
                return std::ranges::any_of(found->second,
                                           [token](const auto& block)
                                           {
                                               return token >= block.first && token <= block.second;
                                           });
            };
            const auto insideText = [&found, &t](const std::size_t offset)
            {
                return std::ranges::any_of(found->second,
                                           [offset, &t](const auto& block)
                                           {
                                               return offset >= t[block.first].m_offset && offset < t[block.second].m_offset + t[block.second].m_length;
                                           });
            };
            std::erase_if(unit.m_analysis.m_references,
                          [&inside](const ScriptAssetReference& reference)
                          {
                              return inside(reference.m_first_token);
                          });
            std::erase_if(unit.m_analysis.m_files,
                          [&inside](const ScriptFileReference& file)
                          {
                              return inside(file.m_first_token);
                          });
            std::erase_if(unit.m_edits,
                          [&insideText](const ScriptEdit& edit)
                          {
                              return insideText(edit.m_offset);
                          });
            std::optional<std::size_t> covered;
            for (const auto& [first, last] : found->second)
            {
                if (covered && last <= *covered)
                    continue;
                covered = last;
                const auto offset = t[first].m_offset;
                const auto end = t[last].m_offset + t[last].m_length;
                const auto lines = std::ranges::count(std::string_view(unit.m_text).substr(offset, end - offset), '\n');
                unit.m_edits.emplace_back(offset, end - offset, std::string(static_cast<std::size_t>(lines), '\n'));
            }
        }
        return plan;
    }
} // namespace porting::iw3_iw4
