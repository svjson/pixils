#ifndef PIXILS__RUNTIME__VIEW_MUTATION_H
#define PIXILS__RUNTIME__VIEW_MUTATION_H

#include <memory>
#include <roo/runtime/value.h>
#include <string_view>
#include <vector>

namespace Roo
{
  class Context;
  class MapSchema;
  class TypeRef;
} // namespace Roo

namespace Pixils::Runtime
{
  struct View;
  struct ViewDefinition;

  class ViewMutationTransaction
  {
   public:
    explicit ViewMutationTransaction(const std::shared_ptr<View>& current_view);

    View& current_view() const;
    void mutate(View& view, const Roo::sptr_val& mutation, Roo::Context& context);
    void commit();

   private:
    struct DefinitionMember
    {
      std::string_view key;
      Roo::sptr_val ViewDefinition::* field;
      const Roo::TypeRef* type;
    };

    struct Entry
    {
      std::shared_ptr<View> view;
      Roo::sptr_val draft;
    };

    static const std::vector<DefinitionMember>& definition_members();
    static Roo::MapSchema& definition_schema();
    static Roo::sptr_val definition_map(const ViewDefinition& definition);
    static void normalize_definition_map(Roo::Context& context, Roo::sptr_val& definition);
    static bool definition_changed(const ViewDefinition& definition,
                                   const Roo::sptr_val& candidate);
    static void apply_definition(ViewDefinition& definition, const Roo::sptr_val& candidate);

    std::shared_ptr<View> current;
    std::vector<Entry> entries;
  };
} // namespace Pixils::Runtime

#endif /* PIXILS__RUNTIME__VIEW_MUTATION_H */
