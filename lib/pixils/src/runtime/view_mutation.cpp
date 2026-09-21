#include "pixils/runtime/view_mutation.h"

#include "pixils/runtime/view.h"

#include <algorithm>
#include <roo/context.h>
#include <roo/exec.h>
#include <roo/host/schema.h>
#include <roo/runtime/dict.h>
#include <roo/type.h>
#include <string>
#include <unordered_map>
#include <utility>

namespace Pixils::Runtime
{
  const std::vector<ViewMutationTransaction::DefinitionMember>& ViewMutationTransaction::
    definition_members()
  {
    static const std::vector<DefinitionMember> members = {
      DefinitionMember{"update", &ViewDefinition::update, &Roo::Type::FUNCTION},
    };
    return members;
  }

  Roo::MapSchema& ViewMutationTransaction::definition_schema()
  {
    static Roo::MapSchema schema = []
    {
      std::unordered_map<std::string, const Roo::TypeRef*> optional;
      for (const auto& member : definition_members())
      {
        optional.emplace(member.key, member.type);
      }
      return Roo::MapSchema({}, optional);
    }();
    return schema;
  }

  Roo::sptr_val ViewMutationTransaction::definition_map(const ViewDefinition& definition)
  {
    auto result = Roo::map({});
    for (const auto& member : definition_members())
    {
      Roo::Dict::set_property(result,
                              Roo::keyword(std::string(member.key)),
                              definition.*member.field);
    }
    return result;
  }

  void ViewMutationTransaction::normalize_definition_map(Roo::Context& context,
                                                         Roo::sptr_val& definition)
  {
    auto values = definition_schema().bind(context, *definition);
    for (const auto& member : definition_members())
    {
      if (!values.contains(std::string(member.key))) continue;
      Roo::Dict::set_property(definition,
                              Roo::keyword(std::string(member.key)),
                              values.val(std::string(member.key)));
    }
  }

  bool ViewMutationTransaction::definition_changed(const ViewDefinition& definition,
                                                   const Roo::sptr_val& candidate)
  {
    const auto& members = definition_members();
    return std::any_of(
      members.begin(),
      members.end(),
      [&](const DefinitionMember& member)
      {
        return definition.*member.field !=
               Roo::Dict::get_property(candidate, Roo::keyword(std::string(member.key)));
      });
  }

  void ViewMutationTransaction::apply_definition(ViewDefinition& definition,
                                                 const Roo::sptr_val& candidate)
  {
    for (const auto& member : definition_members())
    {
      definition.*member.field =
        Roo::Dict::get_property(candidate, Roo::keyword(std::string(member.key)));
    }
  }

  ViewMutationTransaction::ViewMutationTransaction(const std::shared_ptr<View>& current_view)
    : current(current_view)
  {
  }

  View& ViewMutationTransaction::current_view() const
  {
    return *current;
  }

  void ViewMutationTransaction::mutate(View& view,
                                       const Roo::sptr_val& mutation,
                                       Roo::Context& context)
  {
    auto target = view.shared_from_this();
    auto entry =
      std::find_if(entries.begin(),
                   entries.end(),
                   [&target](const Entry& candidate) { return candidate.view == target; });
    auto draft = entry == entries.end() ? definition_map(*view.definition)
                                        : Roo::Dict::shallow_copy(entry->draft);
    Roo::sptr_val_v mutation_args = {draft};
    mutation->exec().execute(context, mutation_args);
    normalize_definition_map(context, draft);
    if (entry == entries.end())
    {
      entries.push_back(Entry{.view = std::move(target), .draft = std::move(draft)});
      return;
    }
    entry->draft = std::move(draft);
  }

  void ViewMutationTransaction::commit()
  {
    for (auto& entry : entries)
    {
      if (!definition_changed(*entry.view->definition, entry.draft)) continue;
      apply_definition(entry.view->detach_definition(), entry.draft);
    }
  }
} // namespace Pixils::Runtime
