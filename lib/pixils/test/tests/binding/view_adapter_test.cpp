#include <pixils/binding/pixils_namespace.h>
#include <pixils/runtime/view.h>

#include <gtest/gtest.h>

TEST(ViewAdapterTest, wrapped_view_remains_alive_for_adapter_lifetime)
{
  auto view = std::make_shared<Pixils::Runtime::View>();
  view->id = "retained";
  std::weak_ptr<Pixils::Runtime::View> weak_view = view;
  auto adapter = Pixils::Script::ViewAdapter::wrap(view);

  view.reset();

  ASSERT_FALSE(weak_view.expired());
  EXPECT_EQ(Roo::obj<Pixils::Runtime::View>(*adapter).id, "retained");

  adapter.reset();

  EXPECT_TRUE(weak_view.expired());
}
