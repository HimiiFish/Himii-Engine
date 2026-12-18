#include "Hepch.h"
#include "Platform/OpenGL/OpenGLFramebuffer.h"
#include "glad/glad.h"

namespace Himii
{
    static const uint32_t s_MaxFramebufferSize = 8192;

    namespace Utils
    {
        static GLenum TextureTarget(bool multisampled)
        {
            return multisampled ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;
        }

        static void CreateTextures(bool multisampled, uint32_t *outID, uint32_t count)
        {
            glCreateTextures(TextureTarget(multisampled), count, outID);
        }

        static void BindTexture(bool multisampled, uint32_t id)
        {
            glBindTexture(TextureTarget(multisampled), id);
        }

        static void AttachColorTexture(uint32_t id, int samples, GLenum internalFormat, GLenum format,
                                       GLenum dataType, uint32_t width, uint32_t height, int index)
        {
            bool multisampled = samples > 1;
            if (multisampled)
            {
                glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, samples, internalFormat, width, height, GL_FALSE);
            }
            else
            {
                glTexImage2D(GL_TEXTURE_2D, 0, internalFormat, width, height, 0, format, dataType, nullptr);
                // 拾取附件保存整数标识，线性过滤会使整数纹理无法被采样。
                const GLint filter = format == GL_RED_INTEGER ? GL_NEAREST : GL_LINEAR;
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            }
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + index, TextureTarget(multisampled), id, 0);
        }

        static void AttachDepthtexture(uint32_t id, int samples, GLenum format, uint32_t width, uint32_t height)
        {
            bool multisampled = samples > 1;
            if (multisampled)
            {
                glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, samples, format, width, height, GL_FALSE);
            }
            else
            {
                glTexStorage2D(GL_TEXTURE_2D, 1, format, width, height);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
            }
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, TextureTarget(multisampled), id, 0);
        }

        static void AttachShadowMapDepthTexture(uint32_t id, int samples, uint32_t width, uint32_t height)
        {
            bool multisampled = samples > 1;
            if (multisampled)
            {
                glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, samples, GL_DEPTH_COMPONENT32F, width, height,
                                        GL_FALSE);
            }
            else
            {
                glTexStorage2D(GL_TEXTURE_2D, 1, GL_DEPTH_COMPONENT32F, width, height);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_BORDER);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
                const float borderColor[] = {1.0f, 1.0f, 1.0f, 1.0f};
                glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, borderColor);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
            }
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, TextureTarget(multisampled), id, 0);
        }

        static bool IsDepthFormat(FramebufferFormat format)
        {
            switch (format)
            {
                case FramebufferFormat::DEPTH24STENCIL8:
                case FramebufferFormat::DEPTH32:
                    return true;
            }
            return false;
        }

        static GLenum HimiiFBTextureFormatToGL(FramebufferFormat format)
        {
            switch (format)
            {
                case FramebufferFormat::RGBA8:
                    return GL_RGBA8;
                case FramebufferFormat::RGBA16F:
                    return GL_RGBA;
                case FramebufferFormat::RED_INTEGER:
                    return GL_RED_INTEGER;
                case FramebufferFormat::DEPTH24STENCIL8:
                    return GL_DEPTH24_STENCIL8;
                case FramebufferFormat::DEPTH32:
                    return GL_DEPTH_COMPONENT32F;
            }
            HIMII_CORE_ASSERT(false, "Unknown FramebufferFormat!");
            return 0;
        }
    } // namespace Utils

    OpenGLFramebuffer::OpenGLFramebuffer(const FramebufferSpecification &spec) : m_Specification(spec)
    {
        for (auto spec: m_Specification.Attachments.Attachments)
        {
            if (!Utils::IsDepthFormat(spec.TextureFormat))
            {
                m_ColorAttachmentSpecifications.emplace_back(spec);
            }
            else
            {
                m_DepthAttachmentSpecification = spec;
            }
        }
        Invalidate();
    }

    OpenGLFramebuffer::~OpenGLFramebuffer()
    {
        glDeleteFramebuffers(1, &m_RendererID);
        glDeleteTextures(m_ColorAttachments.size(), m_ColorAttachments.data());
        glDeleteTextures(1, &m_DepthAttachment);
    }

    void OpenGLFramebuffer::Invalidate()
    {
        //clear framebuffer
        if (m_RendererID)
        {
            glDeleteFramebuffers(1, &m_RendererID);
            glDeleteTextures(m_ColorAttachments.size(), m_ColorAttachments.data());
            glDeleteTextures(1, &m_DepthAttachment);

            m_ColorAttachments.clear();
            m_DepthAttachment = 0;
        }

        glCreateFramebuffers(1, &m_RendererID);
        glBindFramebuffer(GL_FRAMEBUFFER, m_RendererID);

        bool multisampled = m_Specification.Samples > 1;

        // Attachments
        if (m_ColorAttachmentSpecifications.size())
        {
            m_ColorAttachments.resize(m_ColorAttachmentSpecifications.size());
            Utils::CreateTextures(multisampled, m_ColorAttachments.data(), m_ColorAttachments.size());
            for (size_t i = 0; i < m_ColorAttachments.size(); i++)
            {
                Utils::BindTexture(multisampled, m_ColorAttachments[i]);
                switch (m_ColorAttachmentSpecifications[i].TextureFormat)
                {
                    case FramebufferFormat::RGBA8:
                        Utils::AttachColorTexture(m_ColorAttachments[i], m_Specification.Samples, GL_RGBA8, GL_RGBA,
                                                  GL_UNSIGNED_BYTE, m_Specification.Width, m_Specification.Height,
                                                  (int)i);
                        break;
                    case FramebufferFormat::RGBA16F:
                        Utils::AttachColorTexture(m_ColorAttachments[i], m_Specification.Samples, GL_RGBA16F, GL_RGBA,
                                                  GL_FLOAT, m_Specification.Width, m_Specification.Height, (int)i);
                        break;
                    case FramebufferFormat::RED_INTEGER:
                        Utils::AttachColorTexture(m_ColorAttachments[i], m_Specification.Samples, GL_R32I, GL_RED_INTEGER,
                                                  GL_INT, m_Specification.Width, m_Specification.Height, (int)i);
                        break;
                    default:
                        HIMII_CORE_ASSERT(false, "Unknown FramebufferFormat!");
                }
            }
        }

        if (m_DepthAttachmentSpecification.TextureFormat != FramebufferFormat::None)
        {
            Utils::CreateTextures(multisampled, &m_DepthAttachment, 1);
            Utils::BindTexture(multisampled, m_DepthAttachment);
            switch (m_DepthAttachmentSpecification.TextureFormat)
            {
                case FramebufferFormat::DEPTH24STENCIL8:
                    Utils::AttachDepthtexture(m_DepthAttachment, m_Specification.Samples, GL_DEPTH24_STENCIL8,
                                             m_Specification.Width, m_Specification.Height);
                    break;
                case FramebufferFormat::DEPTH32:
                    Utils::AttachShadowMapDepthTexture(m_DepthAttachment, m_Specification.Samples,
                                                       m_Specification.Width, m_Specification.Height);
                    break;
            }
        }

        if (m_ColorAttachments.size() > 1)
        {
            HIMII_CORE_ASSERT(m_ColorAttachments.size() <= 4);
            GLenum buffers[4] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2,
                                 GL_COLOR_ATTACHMENT3};
            glDrawBuffers((GLsizei)m_ColorAttachments.size(), buffers);
        }
        else if (m_ColorAttachments.empty())
        {
            // Only depth-pass
            glDrawBuffer(GL_NONE);
            glReadBuffer(GL_NONE);
        }

        HIMII_CORE_ASSERT(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
                       "Framebuffer is incomplete!");
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    void OpenGLFramebuffer::Bind()
    {
        glBindFramebuffer(GL_FRAMEBUFFER, m_RendererID);
        glViewport(0, 0, m_Specification.Width, m_Specification.Height);
    }

    void OpenGLFramebuffer::Unbind()
    {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    void OpenGLFramebuffer::BindCapturingPrevious()
    {
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &m_PreviousFramebuffer);
        glGetIntegerv(GL_VIEWPORT, m_PreviousViewport);
        m_HasCapturedPrevious = true;
        Bind();
    }

    void OpenGLFramebuffer::UnbindRestoringPrevious()
    {
        if (m_HasCapturedPrevious)
        {
            glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(m_PreviousFramebuffer));
            glViewport(m_PreviousViewport[0], m_PreviousViewport[1], m_PreviousViewport[2],
                       m_PreviousViewport[3]);
            m_HasCapturedPrevious = false;
            return;
        }
        Unbind();
    }
    void OpenGLFramebuffer::Resize(uint32_t width, uint32_t height)
    {
        if (width == 0 || height == 0 || width > s_MaxFramebufferSize || height > s_MaxFramebufferSize)
        {
            HIMII_CORE_WARNING("Attempted to resize framebuffer to {0}, {1}", width, height);
            return;
        }
        m_Specification.Width = width;
        m_Specification.Height = height;

        Invalidate();
    }
    int OpenGLFramebuffer::ReadPixel(uint32_t attachmentIndex, int x, int y)
    {
        HIMII_CORE_ASSERT(attachmentIndex < m_ColorAttachments.size());

        glReadBuffer(GL_COLOR_ATTACHMENT0 + attachmentIndex);
        int pixelData;
        glReadPixels(x, y, 1, 1, GL_RED_INTEGER, GL_INT, &pixelData);
        return pixelData;
    }

    void OpenGLFramebuffer::ClearAttachment(uint32_t attachmentIndex, int value)
    {
        HIMII_CORE_ASSERT(attachmentIndex < m_ColorAttachments.size());

        auto &spec = m_ColorAttachmentSpecifications[attachmentIndex];
        glClearTexImage(m_ColorAttachments[attachmentIndex], 0, Utils::HimiiFBTextureFormatToGL(spec.TextureFormat),
                        GL_INT, &value);
    }

    void OpenGLFramebuffer::ReadColorPixels(uint32_t attachmentIndex, std::vector<uint8_t> &outRgbaBytes)
    {
        HIMII_CORE_ASSERT(attachmentIndex < m_ColorAttachments.size());
        Bind();
        glReadBuffer(GL_COLOR_ATTACHMENT0 + attachmentIndex);
        const uint32_t pixelCount = m_Specification.Width * m_Specification.Height;
        outRgbaBytes.resize(static_cast<size_t>(pixelCount) * 4u);
        glReadPixels(0, 0, static_cast<GLsizei>(m_Specification.Width),
                     static_cast<GLsizei>(m_Specification.Height), GL_RGBA, GL_UNSIGNED_BYTE,
                     outRgbaBytes.data());
    }

    void OpenGLFramebuffer::BindColorAttachment(uint32_t attachmentIndex, uint32_t slot) const
    {
        HIMII_CORE_ASSERT(attachmentIndex < m_ColorAttachments.size());
        glBindTextureUnit(slot, m_ColorAttachments[attachmentIndex]);
    }

    void OpenGLFramebuffer::BindDepthAttachment(uint32_t slot) const
    {
        HIMII_CORE_ASSERT(m_DepthAttachment != 0);
        glBindTextureUnit(slot, m_DepthAttachment);
    }
} // namespace Himii
