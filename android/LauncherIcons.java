import java.awt.Graphics2D;
import java.awt.RenderingHints;
import java.awt.image.BufferedImage;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Arrays;
import java.util.Comparator;
import javax.imageio.ImageIO;

/** Generates Android launcher mipmaps from a square image. */
public final class LauncherIcons {
  private record Density(String name, int size) {}

  private static final Density[] DENSITIES = {
    new Density("mdpi", 48),
    new Density("hdpi", 72),
    new Density("xhdpi", 96),
    new Density("xxhdpi", 144),
    new Density("xxxhdpi", 192)
  };

  /** Writes changed icon resources or clears them when no source is supplied. */
  public static void main(String[] args) throws IOException {
    if (args.length != 2) {
      System.err.println("Usage: java LauncherIcons.java <resource-dir> <image-or-empty>");
      System.exit(2);
    }

    Path resources = Path.of(args[0]);
    if (args[1].isEmpty()) {
      if (Files.exists(resources)) {
        try (var paths = Files.walk(resources)) {
          for (Path path : paths.sorted(Comparator.reverseOrder()).toList()) {
            Files.delete(path);
          }
        }
      }
      Files.createDirectories(resources);
      return;
    }

    Path source = Path.of(args[1]);
    if (!Files.isRegularFile(source)) {
      throw new IllegalArgumentException("Launcher icon image is missing: " + source);
    }
    BufferedImage image = ImageIO.read(source.toFile());
    if (image == null || image.getWidth() != image.getHeight()) {
      throw new IllegalArgumentException("Launcher icon image must be square: " + source);
    }

    for (Density density : DENSITIES) {
      BufferedImage scaled = image;
      while (scaled.getWidth() / 2 >= density.size()) {
        scaled = scale(scaled, scaled.getWidth() / 2);
      }
      if (scaled.getWidth() != density.size()) {
        scaled = scale(scaled, density.size());
      }

      ByteArrayOutputStream encoded = new ByteArrayOutputStream();
      if (!ImageIO.write(scaled, "png", encoded)) {
        throw new IOException("No PNG writer is available");
      }
      byte[] png = encoded.toByteArray();
      Path target = resources.resolve("mipmap-" + density.name()).resolve("ic_launcher.png");
      if (!Files.exists(target) || !Arrays.equals(Files.readAllBytes(target), png)) {
        Files.createDirectories(target.getParent());
        Files.write(target, png);
      }
    }
  }

  /** Scales one image with bicubic interpolation. */
  private static BufferedImage scale(BufferedImage source, int size) {
    BufferedImage target = new BufferedImage(size, size, BufferedImage.TYPE_INT_ARGB);
    Graphics2D graphics = target.createGraphics();
    try {
      graphics.setRenderingHint(RenderingHints.KEY_INTERPOLATION,
                                RenderingHints.VALUE_INTERPOLATION_BICUBIC);
      graphics.setRenderingHint(RenderingHints.KEY_RENDERING,
                                RenderingHints.VALUE_RENDER_QUALITY);
      graphics.drawImage(source, 0, 0, size, size, null);
    } finally {
      graphics.dispose();
    }
    return target;
  }
}
