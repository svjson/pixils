#include <pixils/io/sdl_read_stream.h>

#include <SDL3/SDL_iostream.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <gtest/gtest.h>
#include <memory>
#include <optional>
#include <roo/exception.h>
#include <roo/io/read_stream.h>

namespace
{
  class TrackedReadStream final : public Roo::ReadStream
  {
   public:
    explicit TrackedReadStream(int& closed)
      : closed(closed)
    {
    }

    ~TrackedReadStream() override { ++closed; }

    std::size_t read(std::span<std::byte> buffer) override
    {
      if (position == data.size()) return 0;
      const auto count = std::min(buffer.size(), data.size() - position);
      std::copy_n(data.data() + position, count, buffer.data());
      position += count;
      return count;
    }

    std::optional<std::uint64_t> seek(std::int64_t offset, Roo::SeekOrigin origin) override
    {
      const auto base = origin == Roo::SeekOrigin::START     ? 0
                        : origin == Roo::SeekOrigin::CURRENT ? position
                                                             : data.size();
      const auto target = static_cast<std::int64_t>(base) + offset;
      if (target < 0 || target > static_cast<std::int64_t>(data.size()))
      {
        throw Roo::IOException("Seek outside test stream");
      }
      position = static_cast<std::size_t>(target);
      return position;
    }

    std::optional<std::uint64_t> size() const override { return data.size(); }

   private:
    int& closed;
    std::array<std::byte, 3> data{std::byte{0}, std::byte{255}, std::byte{42}};
    std::size_t position = 0;
  };

  class FailingReadStream final : public Roo::ReadStream
  {
   public:
    std::size_t read(std::span<std::byte>) override
    {
      throw Roo::IOException("Read failed");
    }
  };
} // namespace

TEST(SDLReadStream, reads_binary_bytes_and_closes_owned_stream)
{
  int closed = 0;
  SDL_IOStream* io =
    Pixils::IO::open_sdl_read_stream(std::make_unique<TrackedReadStream>(closed));
  ASSERT_NE(io, nullptr);
  EXPECT_EQ(SDL_GetIOSize(io), 3);

  std::array<std::byte, 4> bytes{};
  EXPECT_EQ(SDL_ReadIO(io, bytes.data(), bytes.size()), 3u);
  EXPECT_EQ(bytes[0], std::byte{0});
  EXPECT_EQ(bytes[1], std::byte{255});
  EXPECT_EQ(bytes[2], std::byte{42});
  EXPECT_EQ(SDL_ReadIO(io, bytes.data(), 1), 0u);
  EXPECT_EQ(SDL_GetIOStatus(io), SDL_IO_STATUS_EOF);
  EXPECT_EQ(SDL_SeekIO(io, 1, SDL_IO_SEEK_SET), 1);
  EXPECT_EQ(SDL_ReadIO(io, bytes.data(), 1), 1u);
  EXPECT_EQ(bytes[0], std::byte{255});

  EXPECT_TRUE(SDL_CloseIO(io));
  EXPECT_EQ(closed, 1);
}

TEST(SDLReadStream, converts_native_read_failure_to_sdl_error)
{
  SDL_IOStream* io = Pixils::IO::open_sdl_read_stream(std::make_unique<FailingReadStream>());
  ASSERT_NE(io, nullptr);
  std::byte byte{};
  EXPECT_EQ(SDL_ReadIO(io, &byte, 1), 0u);
  EXPECT_EQ(SDL_GetIOStatus(io), SDL_IO_STATUS_ERROR);
  EXPECT_TRUE(SDL_CloseIO(io));
}
