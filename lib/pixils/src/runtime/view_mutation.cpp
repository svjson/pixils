#include "pixils/runtime/view_mutation.h"

#include "pixils/runtime/view.h"

#include <algorithm>
#include <roo/context.h>
#include <roo/exec.h>
#include <roo/host/schema.h>
#include <roo/runtime/deep_copy.h>
#include <roo/runtime/dict.h>
#include <roo/runtime/seq.h>
#include <roo/type.h>
#include <string>
#include <unordered_map>
#include <utility>

namespace Pixils::Runtime
{
  const std::vector<ViewMutationTransaction::DefinitionMember>& ViewMutationTransaction::
    definition_members()
  {
    static const Roo::MultiRef class_names_type(
      {&Roo::Type::KEYWORD, &Roo::Type::VECTOR_OF_KEYWORD},
      "Keyword|[Keyword]");
    static const Roo::MultiRef key_held_type({&Roo::Type::FUNCTION, &Roo::Type::MAP},
                                             "Function|Map");
    static const std::vector<DefinitionMember> members = {
      DefinitionMember{"update", &ViewDefinition::update, &Roo::Type::FUNCTION},
      DefinitionMember{"render", &ViewDefinition::render, &Roo::Type::FUNCTION},
      DefinitionMember{"class",
                       nullptr,
                       &class_names_type,
                       DefinitionMember::Kind::CLASS_NAMES,
                       true},
      DefinitionMember{"action-map", &ViewDefinition::action_map, &Roo::Type::MAP},
      DefinitionMember{"on-key-down", &ViewDefinition::on_key_down, &Roo::Type::FUNCTION},
      DefinitionMember{"on-key-held", &ViewDefinition::on_key_held, &key_held_type},
      DefinitionMember{"on-key-up", &ViewDefinition::on_key_up, &Roo::Type::FUNCTION},
      DefinitionMember{"on-mouse-down",
                       &ViewDefinition::on_mouse_down,
                       &Roo::Type::FUNCTION},
      DefinitionMember{"on-mouse-up", &ViewDefinition::on_mouse_up, &Roo::Type::FUNCTION},
      DefinitionMember{"on-click", &ViewDefinition::on_click, &Roo::Type::FUNCTION},
      DefinitionMember{"on-double-click",
                       &ViewDefinition::on_double_click,
                       &Roo::Type::FUNCTION},
      DefinitionMember{"on-mouse-enter",
                       &ViewDefinition::on_mouse_enter,
                       &Roo::Type::FUNCTION},
      DefinitionMember{"on-mouse-leave",
                       &ViewDefinition::on_mouse_leave,
                       &Roo::Type::FUNCTION},
      DefinitionMember{"on-mouse-motion",
                       &ViewDefinition::on_mouse_motion,
                       &Roo::Type::FUNCTION},
      DefinitionMember{"on-mouse-wheel",
                       &ViewDefinition::on_mouse_wheel,
                       &Roo::Type::FUNCTION},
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

  std::vector<std::string> ViewMutationTransaction::class_names_from_value(
    const Roo::sptr_val& value)
  {
    std::vector<std::string> classes;
    if (!value || value->type == Roo::Value::Type::NIL) return classes;
    if (value->type == Roo::Value::Type::KEYWORD)
    {
      classes.push_back(value->str());
      return classes;
    }
    for (const auto& class_name : Roo::get_children(*value))
    {
      classes.push_back(class_name->str());
    }
    return classes;
  }

  Roo::sptr_val ViewMutationTransaction::member_value(const ViewDefinition& definition,
                                                      const DefinitionMember& member)
  {
    if (member.kind == DefinitionMember::Kind::CLASS_NAMES)
    {
      Roo::sptr_val_v classes;
      classes.reserve(definition.class_names.size());
      for (const std::string& class_name : definition.class_names)
      {
        classes.push_back(Roo::keyword(class_name));
      }
      return Roo::vector(classes);
    }
    return definition.*member.field;
  }

  bool ViewMutationTransaction::member_changed(const ViewDefinition& definition,
                                               const DefinitionMember& member,
                                               const Roo::sptr_val& candidate)
  {
    if (member.kind == DefinitionMember::Kind::CLASS_NAMES)
    {
      return definition.class_names != class_names_from_value(candidate);
    }

    const Roo::sptr_val& current = definition.*member.field;
    if (current == candidate) return false;
    if (!current || !candidate) return true;
    return !(*current == *candidate);
  }

  void ViewMutationTransaction::apply_member(ViewDefinition& definition,
                                             const DefinitionMember& member,
                                             const Roo::sptr_val& candidate)
  {
    if (member.kind == DefinitionMember::Kind::CLASS_NAMES)
    {
      definition.class_names = class_names_from_value(candidate);
      return;
    }
    definition.*member.field = candidate;
  }

  Roo::sptr_val ViewMutationTransaction::definition_map(const ViewDefinition& definition)
  {
    auto result = Roo::map({});
    for (const auto& member : definition_members())
    {
      Roo::Dict::set_property(result,
                              Roo::keyword(std::string(member.key)),
                              member_value(definition, member));
    }
    return Roo::deep_copy(result);
  }

  void ViewMutationTransaction::normalize_definition_map(Roo::Context& context,
                                                         Roo::sptr_val& definition)
  {
    auto projected = Roo::map({});
    for (const auto& member : definition_members())
    {
      const std::string key(member.key);
      if (!Roo::Dict::contains_key(*definition, key)) continue;
      Roo::Dict::set_property(projected,
                              Roo::keyword(key),
                              Roo::Dict::get_property(definition, Roo::keyword(key)));
    }

    auto values = definition_schema().bind(context, *projected);
    auto normalized = Roo::map({});
    for (const auto& member : definition_members())
    {
      if (!values.contains(std::string(member.key))) continue;
      Roo::Dict::set_property(normalized,
                              Roo::keyword(std::string(member.key)),
                              values.val(std::string(member.key)));
    }
    definition = Roo::deep_copy(normalized);
  }

  void ViewMutationTransaction::apply_definition(View& view, const Roo::sptr_val& candidate)
  {
    std::vector<const DefinitionMember*> changed;
    bool invalidates_style = false;
    for (const auto& member : definition_members())
    {
      auto value = Roo::Dict::get_property(candidate, Roo::keyword(std::string(member.key)));
      if (!member_changed(*view.definition, member, value)) continue;
      changed.push_back(&member);
      invalidates_style = invalidates_style || member.invalidates_style;
    }
    if (changed.empty()) return;

    ViewDefinition& definition = view.detach_definition();
    for (const auto* member : changed)
    {
      apply_member(
        definition,
        *member,
        Roo::Dict::get_property(candidate, Roo::keyword(std::string(member->key))));
    }
    if (invalidates_style)
    {
      view.style_view.invalidate();
      view.mark_style_changed();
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
                                        : Roo::deep_copy(entry->draft);
    Roo::sptr_val_v mutation_args = {draft};
    auto result = mutation->exec().execute(context, mutation_args);
    if (!result || result->type == Roo::Value::Type::NIL ||
        !Roo::Type::COMPLEX.is_type_of(*result))
    {
      return;
    }
    normalize_definition_map(context, result);
    if (entry == entries.end())
    {
      entries.push_back(Entry{.view = std::move(target), .draft = std::move(result)});
      return;
    }
    entry->draft = std::move(result);
  }

  void ViewMutationTransaction::commit()
  {
    for (auto& entry : entries)
    {
      apply_definition(*entry.view, entry.draft);
    }
  }
} // namespace Pixils::Runtime
