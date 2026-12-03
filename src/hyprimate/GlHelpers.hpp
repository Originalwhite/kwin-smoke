#pragma once
// Stand-ins for the few hyprimate::gl helpers SmokeMaterial.cpp uses. Hyprimate's versions
// coordinate with Hyprland's state tracking; under KWin the effect saves and restores the GL
// state around the whole simulation instead (see GlStateGuard in smokeeffect.cpp).

#include <array>
#include <cstddef>

#include <epoxy/gl.h>

namespace hyprimate::gl {

    // Tightly packed client-memory uploads for the noise texture, restored afterwards.
    class ClientPixelUnpack {
      public:
        ClientPixelUnpack() {
            glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &m_buffer);
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
            for (std::size_t i = 0; i < FIELDS.size(); ++i) {
                glGetIntegerv(FIELDS[i], &m_saved[i]);
                glPixelStorei(FIELDS[i], FIELDS[i] == GL_UNPACK_ALIGNMENT ? 1 : 0);
            }
        }
        ~ClientPixelUnpack() {
            for (std::size_t i = 0; i < FIELDS.size(); ++i) {
                glPixelStorei(FIELDS[i], m_saved[i]);
            }
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, static_cast<GLuint>(m_buffer));
        }
        ClientPixelUnpack(const ClientPixelUnpack &) = delete;
        ClientPixelUnpack &operator=(const ClientPixelUnpack &) = delete;

      private:
        static constexpr std::array<GLenum, 6> FIELDS{GL_UNPACK_ALIGNMENT,
            GL_UNPACK_ROW_LENGTH,
            GL_UNPACK_IMAGE_HEIGHT,
            GL_UNPACK_SKIP_PIXELS,
            GL_UNPACK_SKIP_ROWS,
            GL_UNPACK_SKIP_IMAGES};
        std::array<GLint, FIELDS.size()> m_saved{};
        GLint m_buffer = 0;
    };

    [[nodiscard]] inline bool framebuffer_attachment_is(GLenum attachment, GLuint name, GLenum object_type) {
        GLint attached = 0;
        GLint attached_type = GL_NONE;
        glGetFramebufferAttachmentParameteriv(
            GL_DRAW_FRAMEBUFFER, attachment, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &attached);
        glGetFramebufferAttachmentParameteriv(
            GL_DRAW_FRAMEBUFFER, attachment, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &attached_type);
        return static_cast<GLuint>(attached) == name && static_cast<GLenum>(attached_type) == object_type;
    }

    [[nodiscard]] inline bool allocate_texture_2d(GLenum format, GLsizei width, GLsizei height) {
        glTexStorage2D(GL_TEXTURE_2D, 1, format, width, height);
        GLint immutable = GL_FALSE;
        glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_IMMUTABLE_FORMAT, &immutable);
        return immutable == GL_TRUE;
    }

    [[nodiscard]] inline bool allocate_texture_3d(GLenum format, GLsizei width, GLsizei height, GLsizei depth) {
        glTexStorage3D(GL_TEXTURE_3D, 1, format, width, height, depth);
        GLint immutable = GL_FALSE;
        glGetTexParameteriv(GL_TEXTURE_3D, GL_TEXTURE_IMMUTABLE_FORMAT, &immutable);
        return immutable == GL_TRUE;
    }

    inline void delete_framebuffer(GLuint framebuffer) {
        glDeleteFramebuffers(1, &framebuffer);
    }

}  // namespace hyprimate::gl
